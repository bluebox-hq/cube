#include "hw/sound.h"

#include <math.h>
#include <stdint.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "sound";

#define RATE 22050
#define LENGTH_S 3.2f
#define TOTAL ((int)(LENGTH_S * RATE)) // mono samples, 70560
// Frames per codec write. The BSP creates the I2S channel with the driver defaults (6 DMA descriptors
// of 240 frames, about 65 ms at this rate), so each write parks for roughly a chunk minus that.
#define CHUNK 2048
#define ECHO_S 0.22f
#define ECHO_GAIN 0.18f
#define ECHO_LP_HZ 2000.f
#define ATTACK_S 0.035f // smooth start, no click
#define DECAY_S 0.55f
#define FADE_S 0.06f
// The mix peaks at about 1.3; scale to 95 % of full scale and let the codec set loudness.
#define MASTER (0.95f / 1.30f)
// Above the LVGL, motion and net tasks and on the other core than Wi-Fi, so the DMA ring never
// waits for the next write. Streaming from the pre-rendered buffer is a copy, nothing more.
#define TASK_PRIORITY 10
#define TASK_CORE 1

static const struct {
    float start_s, hz, gain;
} NOTES[] = {
    {0.00f, 587.33f, 1.00f}, // D5
    {0.22f, 880.00f, 0.85f}, // A5
    {0.44f, 1174.66f, 0.70f}, // D6
    {0.66f, 1479.98f, 0.50f}, // F#6
};
#define N_NOTES (sizeof(NOTES) / sizeof(NOTES[0]))

// One note: a sine as a rotating phasor and both envelope exponentials as running products, so a
// sample costs a few multiplies. Equal to gain * exp(-u/DECAY_S) * (1 - exp(-u/ATTACK_S)) * sin(2 pi hz u)
// with u = (n - start) / RATE.
typedef struct {
    int start; // first sample
    float gain;
    float s, c; // sin and cos of the phase
    float rot_s, rot_c; // sin and cos of the phase step
    float decay, decay_k; // exp(-u/DECAY_S) and its per-sample factor
    float attack, attack_k; // exp(-u/ATTACK_S) and its per-sample factor
} osc_t;

static SemaphoreHandle_t s_busy;

static void osc_init(osc_t *o, float start_s, float hz, float gain)
{
    // First sample n with (float)n / RATE - start_s >= 0, the same test the per-sample formula made.
    o->start = (int)(start_s * RATE);
    while ((float)o->start / RATE < start_s) {
        o->start++;
    }
    while (o->start > 0 && (float)(o->start - 1) / RATE >= start_s) {
        o->start--;
    }
    o->gain = gain;
    o->s = 0.f;
    o->c = 1.f;
    o->rot_s = sinf(2.f * (float)M_PI * hz / RATE);
    o->rot_c = cosf(2.f * (float)M_PI * hz / RATE);
    o->decay = 1.f;
    o->decay_k = expf(-1.f / (DECAY_S * RATE));
    o->attack = 1.f;
    o->attack_k = expf(-1.f / (ATTACK_S * RATE));
}

static inline float osc_step(osc_t *o)
{
    float v = o->gain * o->decay * (1.f - o->attack) * o->s;
    float s = o->s * o->rot_c + o->c * o->rot_s;
    o->c = o->c * o->rot_c - o->s * o->rot_s;
    o->s = s;
    o->decay *= o->decay_k;
    o->attack *= o->attack_k;
    return v;
}

static inline void osc_renormalise(osc_t *o)
{
    // The phasor drifts off the unit circle by about one ulp per step; pull it back now and then.
    float k = 1.5f - 0.5f * (o->s * o->s + o->c * o->c);
    o->s *= k;
    o->c *= k;
}

// Renders the whole mono waveform. ring holds ECHO_S of dry signal for the echo tap.
static void render(int16_t *out, float *ring)
{
    const int echo_n = (int)(ECHO_S * RATE), fade_n = (int)(FADE_S * RATE);
    const float lp_a = expf(-2.f * (float)M_PI * ECHO_LP_HZ / RATE);
    osc_t osc[N_NOTES];
    for (size_t i = 0; i < N_NOTES; i++) {
        osc_init(&osc[i], NOTES[i].start_s, NOTES[i].hz, NOTES[i].gain);
    }
    float lp = 0.f;
    int tap = 0;
    for (int n = 0; n < TOTAL; n++) {
        float d = 0.f;
        for (size_t i = 0; i < N_NOTES; i++) {
            if (n >= osc[i].start) {
                d += osc_step(&osc[i]);
            }
        }
        if ((n & 1023) == 0) {
            for (size_t i = 0; i < N_NOTES; i++) {
                osc_renormalise(&osc[i]);
            }
        }
        float delayed = ring[tap]; // dry sample from ECHO_S ago (0 at first)
        ring[tap] = d;
        tap = tap + 1 == echo_n ? 0 : tap + 1;
        lp = (1.f - lp_a) * delayed + lp_a * lp;
        float v = (d + ECHO_GAIN * lp) * MASTER;
        if (n > TOTAL - fade_n) {
            v *= (float)(TOTAL - n) / fade_n;
        }
        v = v > 1.f ? 1.f : v < -1.f ? -1.f : v;
        out[n] = (int16_t)(v * 32767.f);
    }
}

esp_codec_dev_handle_t sound_speaker(void)
{
    static esp_codec_dev_handle_t spk; // I2S and the codec are set up once
    if (!spk) {
        spk = bsp_audio_codec_speaker_init();
    }
    return spk;
}

// Copies the mono buffer to the codec as stereo, CHUNK frames per write.
static void stream(esp_codec_dev_handle_t spk, const int16_t *mono, int16_t *stereo)
{
    for (int n0 = 0; n0 < TOTAL; n0 += CHUNK) {
        int frames = TOTAL - n0 < CHUNK ? TOTAL - n0 : CHUNK;
        for (int i = 0; i < frames; i++) {
            stereo[i * 2] = stereo[i * 2 + 1] = mono[n0 + i];
        }
        if (esp_codec_dev_write(spk, stereo, frames * 2 * (int)sizeof(int16_t)) != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "speaker write failed; sound cut short");
            return;
        }
    }
    vTaskDelay(pdMS_TO_TICKS(80)); // let the DMA ring drain before the channel stops
}

static void play_task(void *arg)
{
    int volume = (int)(intptr_t)arg;
    int16_t *mono = heap_caps_malloc(TOTAL * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    float *ring =
        heap_caps_calloc((size_t)(ECHO_S * RATE), sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    // PSRAM too: the codec write copies it into its own DMA buffers, and internal RAM is short.
    int16_t *stereo = heap_caps_malloc(CHUNK * 2 * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!mono || !ring || !stereo) {
        ESP_LOGW(TAG, "no memory; sound skipped");
    } else {
        render(mono, ring); // all the maths happens here, before the codec starts consuming
        heap_caps_free(ring);
        ring = NULL;
        esp_codec_dev_handle_t spk = sound_speaker();
        esp_codec_dev_sample_info_t fs = {.sample_rate = RATE, .channel = 2, .bits_per_sample = 16};
        if (!spk) {
            ESP_LOGW(TAG, "no speaker; sound skipped");
        } else if (esp_codec_dev_open(spk, &fs) != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "speaker did not open");
        } else {
            esp_codec_dev_set_out_vol(spk, volume);
            stream(spk, mono, stereo);
            esp_codec_dev_close(spk);
        }
    }
    heap_caps_free(mono);
    heap_caps_free(ring);
    heap_caps_free(stereo);
    xSemaphoreGive(s_busy);
    vTaskDeleteWithCaps(NULL); // created WithCaps (PSRAM stack)
}

void sound_play_boot(sound_level_t level)
{
    // Codec output volume 0-100; esp_codec_dev maps it to about -49.5..0 dB, so 45/65 (the first values)
    // were -27/-17 dB and barely audible on the small speaker. Now about -10 and -2.5 dB.
    static const int VOLUME[] = {0, 80, 95};
    if (level <= SOUND_OFF || level > SOUND_MEDIUM) {
        return;
    }
    if (!s_busy) {
        ESP_LOGW(TAG, "sound_init not called; sound skipped");
        return;
    }
    if (xSemaphoreTake(s_busy, 0) != pdTRUE) {
        return; // already playing
    }
    // Stack in PSRAM: the task only renders and writes to the codec, never touches flash.
    if (xTaskCreatePinnedToCoreWithCaps(play_task, "sound", 4096, (void *)(intptr_t)VOLUME[level],
            TASK_PRIORITY, NULL, TASK_CORE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGW(TAG, "no memory for the sound task; sound skipped");
        xSemaphoreGive(s_busy);
    }
}

void sound_init(void)
{
    if (!s_busy) {
        s_busy = xSemaphoreCreateBinary();
        if (s_busy) {
            xSemaphoreGive(s_busy);
        }
    }
}

bool sound_audio_take(uint32_t wait_ms)
{
    return s_busy && xSemaphoreTake(s_busy, pdMS_TO_TICKS(wait_ms)) == pdTRUE;
}

void sound_audio_give(void)
{
    if (s_busy) {
        xSemaphoreGive(s_busy);
    }
}

bool sound_boot_wanted(void)
{
    esp_reset_reason_t r = esp_reset_reason();
    return r == ESP_RST_POWERON || r == ESP_RST_USB || r == ESP_RST_EXT;
}
