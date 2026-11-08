#include "hw/sound.h"

#include <math.h>
#include <stdint.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "sound";

#define RATE 22050
#define LENGTH_S 3.2f
#define BLOCK 512 // frames per write
#define ECHO_S 0.22f
#define ECHO_GAIN 0.18f
#define ECHO_LP_HZ 2000.f
#define ATTACK_S 0.035f // smooth start, no click
#define DECAY_S 0.55f
#define FADE_S 0.06f
// The mix peaks at about 1.3; scale to 95 % of full scale and let the codec set loudness.
#define MASTER (0.95f / 1.30f)

static const struct {
    float start_s, hz, gain;
} NOTES[] = {
    {0.00f, 587.33f, 1.00f}, // D5
    {0.22f, 880.00f, 0.85f}, // A5
    {0.44f, 1174.66f, 0.70f}, // D6
    {0.66f, 1479.98f, 0.50f}, // F#6
};

static SemaphoreHandle_t s_busy;

static float dry(int n)
{
    float t = (float)n / RATE, v = 0.f;
    for (size_t i = 0; i < sizeof(NOTES) / sizeof(NOTES[0]); i++) {
        float u = t - NOTES[i].start_s;
        if (u >= 0.f) {
            float env = expf(-u / DECAY_S) * (1.f - expf(-u / ATTACK_S));
            v += NOTES[i].gain * env * sinf(2.f * (float)M_PI * NOTES[i].hz * u);
        }
    }
    return v;
}

static esp_codec_dev_handle_t speaker(void)
{
    static esp_codec_dev_handle_t spk; // I2S and the codec are set up once
    if (!spk) {
        spk = bsp_audio_codec_speaker_init();
    }
    return spk;
}

static void render(esp_codec_dev_handle_t spk, float *history, int16_t *block)
{
    const int total = (int)(LENGTH_S * RATE), echo_n = (int)(ECHO_S * RATE), fade_n = (int)(FADE_S * RATE);
    const float lp_a = expf(-2.f * (float)M_PI * ECHO_LP_HZ / RATE);
    float lp = 0.f;
    for (int n0 = 0; n0 < total; n0 += BLOCK) {
        int frames = total - n0 < BLOCK ? total - n0 : BLOCK;
        for (int i = 0; i < frames; i++) {
            int n = n0 + i;
            float d = dry(n);
            float delayed = history[n % echo_n]; // dry sample from ECHO_S ago (0 at first)
            history[n % echo_n] = d;
            lp = (1.f - lp_a) * delayed + lp_a * lp;
            float v = (d + ECHO_GAIN * lp) * MASTER;
            if (n > total - fade_n) {
                v *= (float)(total - n) / fade_n;
            }
            int16_t s = (int16_t)(v * 32767.f);
            block[i * 2] = block[i * 2 + 1] = s;
        }
        esp_codec_dev_write(spk, block, frames * 2 * (int)sizeof(int16_t));
    }
}

static void play_task(void *arg)
{
    int volume = (int)(intptr_t)arg;
    esp_codec_dev_handle_t spk = speaker();
    float *history =
        heap_caps_calloc((size_t)(ECHO_S * RATE), sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int16_t *block = heap_caps_malloc(BLOCK * 2 * sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    esp_codec_dev_sample_info_t fs = {.sample_rate = RATE, .channel = 2, .bits_per_sample = 16};
    if (!spk || !history || !block) {
        ESP_LOGW(TAG, "no speaker or no memory; sound skipped");
    } else if (esp_codec_dev_open(spk, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGW(TAG, "speaker did not open");
    } else {
        esp_codec_dev_set_out_vol(spk, volume);
        render(spk, history, block);
        esp_codec_dev_close(spk);
    }
    heap_caps_free(history);
    heap_caps_free(block);
    xSemaphoreGive(s_busy);
    vTaskDelete(NULL);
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
        s_busy = xSemaphoreCreateBinary();
        if (!s_busy) {
            ESP_LOGW(TAG, "no memory; sound skipped");
            return;
        }
        xSemaphoreGive(s_busy);
    }
    if (xSemaphoreTake(s_busy, 0) != pdTRUE) {
        return; // already playing
    }
    if (xTaskCreate(play_task, "sound", 4096, (void *)(intptr_t)VOLUME[level], 4, NULL) != pdPASS) {
        xSemaphoreGive(s_busy);
    }
}

bool sound_boot_wanted(void)
{
    esp_reset_reason_t r = esp_reset_reason();
    return r == ESP_RST_POWERON || r == ESP_RST_USB || r == ESP_RST_EXT;
}
