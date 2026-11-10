#include "net/voice.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#include "bsp/esp32_s3_touch_amoled_1_75.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "app_config.h"
#include "hw/sound.h"
#include "net/cloud.h"
#include "net/ota.h"
#include "net/wifi.h"

static const char *TAG = "voice";

#define RATE 16000
#define BYTES_PER_S (RATE * 2)
#define WAV_HEADER 44
#define MAX_RECORD_S 15
#define MAX_SAMPLES (MAX_RECORD_S * RATE)
#define MIN_RECORD_MS 400 // shorter is a slip of the finger, not a question
#define MIC_FRAMES 320 // 20 ms per read
#define MIC_GAIN_DB 30.0f
#define DC_POLE 0.995f // high-pass well under speech, removes the ADC offset
#define MAX_ANSWER_BYTES (30 * BYTES_PER_S) // the cloud sends at most 30 s
#define PLAY_FRAMES 1024 // 64 ms per codec write
#define PREBUFFER_BYTES (BYTES_PER_S / 4) // start playing with 250 ms in hand
#define AHEAD_BYTES (2 * BYTES_PER_S) // read ahead of playback by at most this
#define HTTP_TIMEOUT_MS 35000 // the cloud allows 10 s per step, three steps
#define READ_STALL_MS 3000 // once the answer started: longest wait for its next bytes
#define UPLOAD_CHUNK 4096
#define AUDIO_WAIT_MS 4000 // the boot sound may still be playing
#define TASK_STACK 8192
#define TASK_PRIORITY 6
#define TASK_CORE 1 // away from Wi-Fi, like the boot sound

// Conversation after a pick-up (docs/adr/0009): voice activity detection on the cube, energy only.
#define VAD_SKIP_MS 200 // the chime, or the tail of the answer, may still ring in the microphones
#define VAD_ABOVE_DB 10.0 // speech: this far above the noise floor ...
#define VAD_MIN_DB (-52.0) // ... and at least this loud
#define VAD_START_FRAMES 5 // net speech frames (20 ms) before the owner counts as talking
#define VAD_END_MS 700 // this much quiet after speech ends the question
#define VAD_NO_SPEECH_MS 6000 // nothing said for this long: the conversation ends
#define VAD_KEEP_MS 300 // silence kept before and after the speech
#define CHIME_VOLUME 60
typedef struct {
    ui_voice_event_t event;
    uint32_t session;
} voice_msg_t;

typedef enum { STOP_SEND, STOP_CANCEL, STOP_FAILED, STOP_SILENT } stop_t;
// How an answer ended: played to the end, stopped by a tap or a new question, or failed (error shown).
typedef enum { ANSWER_DONE, ANSWER_STOPPED, ANSWER_FAILED } answer_t;

static QueueHandle_t s_queue;
static uint8_t *s_record; // WAV header + MAX_SAMPLES samples, PSRAM
static uint8_t *s_answer; // MAX_ANSWER_BYTES, PSRAM
static int16_t s_frame[MIC_FRAMES * 2]; // one stereo microphone read
static int16_t s_stereo[PLAY_FRAMES * 2]; // one stereo codec write
static bool s_put_down; // the cube was put down during the current conversation

void voice_event(ui_voice_event_t event, uint32_t session)
{
    voice_msg_t m = {.event = event, .session = session};
    if (!s_queue) {
        if (event == UI_VOICE_PRESS || event == UI_VOICE_PICKUP) {
            ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_NOT_SET_UP); // voice_start failed
        }
    } else if (xQueueSend(s_queue, &m, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event %d dropped", (int)event);
    }
}

// What the UI asked meanwhile. A cancel of `session` stops it; a new hold or pick-up stops it too and is
// put back for the main loop. Putting the cube down only sets s_put_down: an answer keeps playing.
static bool interrupted(uint32_t session, bool *released)
{
    voice_msg_t m;
    while (xQueueReceive(s_queue, &m, 0) == pdTRUE) {
        if ((m.event == UI_VOICE_PRESS || m.event == UI_VOICE_PICKUP) && m.session != session) {
            xQueueSendToFront(s_queue, &m, 0);
            return true;
        }
        if (m.session != session) {
            continue; // a late event of an older hold
        }
        if (m.event == UI_VOICE_CANCEL) {
            return true;
        }
        if (m.event == UI_VOICE_RELEASE && released) {
            *released = true;
        }
        if (m.event == UI_VOICE_PUTDOWN) {
            s_put_down = true;
        }
    }
    return false;
}

// 0-100 from the RMS of `n` samples: -60 dBFS and below is 0, -15 dBFS and above is 100.
static int level_of(double sum_squares, int n)
{
    if (n <= 0 || sum_squares <= 0) {
        return 0;
    }
    double db = 20.0 * log10(sqrt(sum_squares / n) / 32768.0);
    int level = (int)((db + 60.0) * 100.0 / 45.0);
    return level < 0 ? 0 : level > 100 ? 100 : level;
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// A canonical header for `data_bytes` of 16 kHz mono 16-bit PCM (contracts/voice.md).
static void wav_header(uint8_t *h, uint32_t data_bytes)
{
    memcpy(h, "RIFF", 4);
    put_le32(h + 4, 36 + data_bytes);
    memcpy(h + 8, "WAVEfmt ", 8);
    put_le32(h + 16, 16);
    h[20] = 1; // PCM
    h[21] = 0;
    h[22] = 1; // mono
    h[23] = 0;
    put_le32(h + 24, RATE);
    put_le32(h + 28, BYTES_PER_S);
    h[32] = 2; // block align
    h[33] = 0;
    h[34] = 16; // bits
    h[35] = 0;
    memcpy(h + 36, "data", 4);
    put_le32(h + 40, data_bytes);
}

// Speech detection for one question of a conversation, fed 20 ms frames.
typedef struct {
    double noise_db; // running noise floor
    int frames; // frames seen
    int voiced; // net speech frames, 0..2 * VAD_START_FRAMES
    bool talking; // the owner started speaking
    int start; // first sample of the speech
    int last_speech; // sample after the last speech frame
    int quiet_ms; // quiet since the last speech frame
} vad_t;

// One frame of `frames` samples ending at sample `end`, with energy `sum_squares`. True when the question
// is over: speech, then VAD_END_MS of quiet.
static bool vad_step(vad_t *v, double sum_squares, int frames, int end)
{
    v->frames++;
    if (v->frames * MIC_FRAMES * 1000 / RATE < VAD_SKIP_MS) {
        return false;
    }
    double db =
        sum_squares > 0 && frames > 0 ? 10.0 * log10(sum_squares / frames / (32768.0 * 32768.0)) : -96.0;
    bool speech = db > v->noise_db + VAD_ABOVE_DB && db > VAD_MIN_DB;
    if (!speech) {
        // Follows the room slowly; a door or a fan raises it over a second or two.
        v->noise_db += 0.05 * (db - v->noise_db);
        v->noise_db = v->noise_db < -80.0 ? -80.0 : v->noise_db > -35.0 ? -35.0 : v->noise_db;
    }
    v->voiced += speech ? 1 : -1;
    v->voiced = v->voiced < 0 ? 0 : v->voiced > 2 * VAD_START_FRAMES ? 2 * VAD_START_FRAMES : v->voiced;
    if (!v->talking && v->voiced >= VAD_START_FRAMES) {
        v->talking = true;
        int back = (VAD_START_FRAMES + 2) * MIC_FRAMES; // the frames that started it
        v->start = end - back > 0 ? end - back : 0;
    }
    if (speech) {
        v->last_speech = end;
        v->quiet_ms = 0;
    } else if (v->talking) {
        v->quiet_ms += frames * 1000 / RATE;
    }
    return v->talking && v->quiet_ms >= VAD_END_MS;
}

// Records one question. Push to talk (`conversation` false): until the finger lifts, 15 s pass, or the UI
// cancels. Conversation: until the owner stops talking, the cube is put down or 15 s pass; STOP_SILENT
// when nothing was said. *samples is how many were kept; in a conversation the recording is cut to the
// speech with VAD_KEEP_MS on each side.
static stop_t record(uint32_t session, bool conversation, int *samples)
{
    *samples = 0;
    esp_codec_dev_handle_t mic = bsp_audio_codec_microphone_init();
    esp_codec_dev_sample_info_t fs = {.sample_rate = RATE, .channel = 2, .bits_per_sample = 16};
    if (!mic || esp_codec_dev_open(mic, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "microphone did not open");
        return STOP_FAILED;
    }
    esp_codec_dev_set_in_gain(mic, MIC_GAIN_DB);
    int16_t *pcm = (int16_t *)(s_record + WAV_HEADER);
    float x1 = 0.f, y1 = 0.f;
    stop_t stop = STOP_SEND;
    int n = 0;
    vad_t vad = {.noise_db = -60.0};
    while (n < MAX_SAMPLES) {
        if (esp_codec_dev_read(mic, s_frame, sizeof(s_frame)) != ESP_CODEC_DEV_OK) {
            ESP_LOGE(TAG, "microphone read failed after %d ms", n * 1000 / RATE);
            stop = STOP_FAILED;
            break;
        }
        double sum = 0;
        int frames = MIC_FRAMES < MAX_SAMPLES - n ? MIC_FRAMES : MAX_SAMPLES - n;
        for (int i = 0; i < frames; i++) {
            // MIC1 and MIC2 (left and right in standard I2S mode), averaged, then the DC offset removed.
            float x = ((float)s_frame[2 * i] + (float)s_frame[2 * i + 1]) * 0.5f;
            float y = x - x1 + DC_POLE * y1;
            x1 = x;
            y1 = y;
            int v = (int)lrintf(y);
            pcm[n + i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            sum += (double)y * y;
        }
        n += frames;
        ui_voice_level(level_of(sum, frames));
        ui_voice_progress((int)((int64_t)n * 1000 / MAX_SAMPLES));
        bool released = false;
        if (interrupted(session, &released)) {
            stop = STOP_CANCEL;
            break;
        }
        if (released) {
            break;
        }
        if (conversation) {
            if (vad_step(&vad, sum, frames, n)) {
                break; // the owner stopped talking
            }
            if (s_put_down || (!vad.talking && n >= VAD_NO_SPEECH_MS * RATE / 1000)) {
                stop = vad.talking ? STOP_SEND : STOP_SILENT;
                break;
            }
        }
    }
    if (conversation && stop == STOP_SEND) {
        if (!vad.talking) {
            stop = STOP_SILENT; // 15 s of noise without speech
        } else {
            int keep = VAD_KEEP_MS * RATE / 1000;
            int from = vad.start - keep > 0 ? vad.start - keep : 0;
            int to = vad.last_speech + keep < n ? vad.last_speech + keep : n;
            memmove(pcm, pcm + from, (size_t)(to - from) * sizeof(int16_t));
            n = to - from;
        }
    }
    esp_codec_dev_close(mic);
    *samples = n;
    return stop;
}

static ui_voice_error_t error_for(int status)
{
    switch (status) {
    case 400:
    case 413:
    case 415:
    case 422:
        return UI_VOICE_ERR_NO_SPEECH;
    case 401:
    case 403:
    case 404: // a cloud without the voice endpoint (deployed before ADR 0008)
    case 503:
        return UI_VOICE_ERR_NOT_SET_UP;
    case 429:
        return UI_VOICE_ERR_BUSY;
    default:
        return UI_VOICE_ERR_UNREACHABLE;
    }
}

typedef enum { READ_OK, READ_FAILED, READ_CANCELLED } read_t;

// Reads exactly `n` bytes, looking for a cancel between reads. Each read waits at most READ_STALL_MS.
static read_t read_exactly(esp_http_client_handle_t c, uint8_t *buf, int n, uint32_t session)
{
    int got = 0;
    while (got < n) {
        int r = esp_http_client_read(c, (char *)buf + got, n - got);
        if (r <= 0) {
            return READ_FAILED;
        }
        got += r;
        if (interrupted(session, NULL)) {
            return READ_CANCELLED;
        }
    }
    return READ_OK;
}

// Plays the answer while it downloads: starts with 250 ms in hand, reads ahead of playback by up to 2 s.
// A read waits at most READ_STALL_MS; a body that ends early is an error, not a shorter answer.
static answer_t play(esp_http_client_handle_t c, uint32_t session, bool conversation)
{
    uint8_t h[WAV_HEADER];
    read_t rd = read_exactly(c, h, WAV_HEADER, session);
    if (rd == READ_CANCELLED) {
        return ANSWER_STOPPED;
    }
    if (rd != READ_OK || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVEfmt ", 8) || memcmp(h + 36, "data", 4) ||
        get_le32(h + 24) != RATE || h[22] != 1 || h[34] != 16) {
        ESP_LOGE(TAG, "answer is not 16 kHz mono 16-bit WAV");
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return ANSWER_FAILED;
    }
    uint32_t total = get_le32(h + 40);
    total = (total > MAX_ANSWER_BYTES ? MAX_ANSWER_BYTES : total) & ~1u;
    uint32_t got = total < PREBUFFER_BYTES ? total : PREBUFFER_BYTES;
    rd = read_exactly(c, s_answer, (int)got, session);
    if (rd != READ_OK) {
        if (rd == READ_FAILED) {
            ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
            return ANSWER_FAILED;
        }
        return ANSWER_STOPPED;
    }
    if (!sound_audio_take(AUDIO_WAIT_MS)) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return ANSWER_FAILED;
    }
    esp_codec_dev_handle_t spk = sound_speaker();
    esp_codec_dev_sample_info_t fs = {.sample_rate = RATE, .channel = 2, .bits_per_sample = 16};
    if (!spk || esp_codec_dev_open(spk, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "speaker did not open");
        sound_audio_give();
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return ANSWER_FAILED;
    }
    // Louder than the boot sound's low setting: an answer was asked for.
    esp_codec_dev_set_out_vol(spk, app_config_get()->sound_level >= 2 ? 95 : 85);
    ui_voice_post(session, UI_VOICE_SPEAKING, UI_VOICE_ERR_NONE);
    uint32_t played = 0;
    bool stopped = false, failed = false;
    while (played < total) {
        if (got < total && got - played < AHEAD_BYTES) {
            uint32_t want = total - got < UPLOAD_CHUNK ? total - got : UPLOAD_CHUNK;
            int r = esp_http_client_read(c, (char *)s_answer + got, (int)want);
            if (r <= 0) {
                failed = true;
                break;
            }
            got += (uint32_t)r;
        }
        if (interrupted(session, NULL)) {
            stopped = true;
            break;
        }
        uint32_t ready = (got - played) & ~1u;
        uint32_t chunk = ready < PLAY_FRAMES * 2 ? ready : PLAY_FRAMES * 2;
        if (chunk == 0) {
            continue; // waiting for the network
        }
        const int16_t *mono = (const int16_t *)(s_answer + played);
        int frames = (int)(chunk / 2);
        double sum = 0;
        for (int i = 0; i < frames; i++) {
            s_stereo[2 * i] = s_stereo[2 * i + 1] = mono[i];
            sum += (double)mono[i] * mono[i];
        }
        ui_voice_level(level_of(sum, frames));
        if (esp_codec_dev_write(spk, s_stereo, frames * 2 * (int)sizeof(int16_t)) != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "speaker write failed");
            failed = true;
            break;
        }
        played += chunk;
    }
    if (!stopped && !failed) {
        vTaskDelay(pdMS_TO_TICKS(80)); // let the DMA ring drain before the channel stops
    }
    esp_codec_dev_close(spk);
    sound_audio_give();
    ESP_LOGI(TAG, "answer: %u of %u ms played%s", (unsigned)(played * 1000 / BYTES_PER_S),
        (unsigned)(total * 1000 / BYTES_PER_S),
        stopped      ? " (stopped)"
            : failed ? " (download failed)"
                     : "");
    if (failed) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return ANSWER_FAILED;
    }
    if (stopped) {
        return ANSWER_STOPPED;
    }
    if (!conversation) {
        ui_voice_post(session, UI_VOICE_IDLE, UI_VOICE_ERR_NONE);
    }
    return ANSWER_DONE; // a conversation decides itself what follows
}

// POST the recording, then play the answer or show what went wrong. `conversation` is the id sent as
// X-Cube-Conversation (ADR 0009), or NULL for a single question.
static answer_t ask(uint32_t session, const char *base, int samples, const char *conversation)
{
    const app_config_t *cfg = app_config_get();
    char url[160 + APP_CFG_STR + 32]; // base (cloud_base_url) + device id + the path
    snprintf(url, sizeof(url), "%s/api/devices/%s/voice", base, cfg->registration_id);
    uint32_t data = (uint32_t)samples * 2;
    wav_header(s_record, data);
    esp_http_client_config_t hc = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = UPLOAD_CHUNK,
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t c = esp_http_client_init(&hc);
    if (!c) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return ANSWER_FAILED;
    }
    // The cube's own key, as for devices/hello and firmware updates; never logged.
    esp_http_client_set_header(c, "X-Cube-Key", cfg->device_key);
    esp_http_client_set_header(c, "Content-Type", "audio/wav");
    esp_http_client_set_header(c, "Accept", "audio/wav");
    if (conversation) {
        esp_http_client_set_header(c, "X-Cube-Conversation", conversation);
    }
    int64_t t0 = esp_timer_get_time();
    int total = WAV_HEADER + (int)data;
    int status = -1;
    bool sent = esp_http_client_open(c, total) == ESP_OK;
    for (int off = 0; sent && off < total;) {
        int w = esp_http_client_write(
            c, (const char *)s_record + off, total - off < UPLOAD_CHUNK ? total - off : UPLOAD_CHUNK);
        if (w <= 0) {
            sent = false;
            break;
        }
        off += w;
        if (interrupted(session, NULL)) {
            ESP_LOGI(TAG, "cancelled while sending");
            esp_http_client_close(c);
            esp_http_client_cleanup(c);
            return ANSWER_STOPPED;
        }
    }
    if (sent && esp_http_client_fetch_headers(c) >= 0) {
        status = esp_http_client_get_status_code(c);
    }
    ESP_LOGI(TAG, "question: %d ms of audio, answer status %d after %d ms", samples * 1000 / RATE, status,
        (int)((esp_timer_get_time() - t0) / 1000));
    answer_t result;
    if (interrupted(session, NULL)) {
        // Tapped away while the cloud was thinking: the answer is not wanted any more.
        result = ANSWER_STOPPED;
    } else if (status == 200) {
        esp_http_client_set_timeout_ms(c, READ_STALL_MS);
        result = play(c, session, conversation != NULL);
    } else {
        ui_voice_post(session, UI_VOICE_ERROR, status < 0 ? UI_VOICE_ERR_UNREACHABLE : error_for(status));
        result = ANSWER_FAILED;
    }
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return result;
}

// The cloud's base URL into `base`, or an error shown and false.
static bool ready(uint32_t session, char *base, size_t cap)
{
    ota_note_activity(); // no automatic update in the middle of a conversation
    if (!app_config_has_device_key() || !cloud_base_url(base, cap)) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_NOT_SET_UP);
        return false;
    }
    if (!wifi_is_connected()) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return false;
    }
    return true;
}

// Two short rising notes: the microphone is now on (ADR 0009). Played whatever the boot sound setting,
// because it says the cube is listening. Needs the audio bus held.
static void chime(void)
{
    esp_codec_dev_handle_t spk = sound_speaker();
    esp_codec_dev_sample_info_t fs = {.sample_rate = RATE, .channel = 2, .bits_per_sample = 16};
    if (!spk || esp_codec_dev_open(spk, &fs) != ESP_CODEC_DEV_OK) {
        return;
    }
    esp_codec_dev_set_out_vol(spk, CHIME_VOLUME);
    static const struct {
        float hz;
        int ms;
    } NOTES[] = {{880.f, 70}, {1318.5f, 110}};
    for (int k = 0; k < 2; k++) {
        int total = NOTES[k].ms * RATE / 1000;
        for (int done = 0; done < total;) {
            int frames = total - done < PLAY_FRAMES ? total - done : PLAY_FRAMES;
            for (int i = 0; i < frames; i++) {
                int j = done + i;
                float env = j < 80 ? j / 80.f : j > total - 400 ? (total - j) / 400.f : 1.f; // no clicks
                float v = 6000.f * env * sinf(2.f * (float)M_PI * NOTES[k].hz * j / RATE);
                s_stereo[2 * i] = s_stereo[2 * i + 1] = (int16_t)v;
            }
            esp_codec_dev_write(spk, s_stereo, frames * 2 * (int)sizeof(int16_t));
            done += frames;
        }
    }
    vTaskDelay(pdMS_TO_TICKS(60)); // let the DMA ring drain
    esp_codec_dev_close(spk);
}

static void session_run(uint32_t session)
{
    char base[160];
    if (!ready(session, base, sizeof(base))) {
        return;
    }
    if (!sound_audio_take(AUDIO_WAIT_MS)) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
        return;
    }
    int samples = 0;
    stop_t stop = record(session, false, &samples);
    sound_audio_give();
    if (stop == STOP_CANCEL) {
        return; // the UI is back already
    }
    if (stop == STOP_FAILED || samples < MIN_RECORD_MS * RATE / 1000) {
        ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_NO_SPEECH);
        return;
    }
    ui_voice_post(session, UI_VOICE_THINKING, UI_VOICE_ERR_NONE); // also when the 15 s ran out
    ask(session, base, samples, NULL);
}

// A conversation (ADR 0009): picked up, so listen; when the owner stops talking, ask and play the answer;
// listen again. Ends when the cube is put down (after the answer that is on its way), when nothing is said
// for VAD_NO_SPEECH_MS, on a tap, or on an error (shown).
static void conversation_run(uint32_t session)
{
    char base[160];
    s_put_down = false;
    if (!ready(session, base, sizeof(base))) {
        return;
    }
    char id[17];
    snprintf(id, sizeof(id), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    for (int turn = 0;; turn++) {
        if (!sound_audio_take(AUDIO_WAIT_MS)) {
            ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_UNREACHABLE);
            return;
        }
        if (turn == 0) {
            chime();
        }
        int samples = 0;
        stop_t stop = record(session, true, &samples);
        sound_audio_give();
        ESP_LOGI(TAG, "conversation turn %d: %s, %d ms", turn,
            stop == STOP_SEND         ? "speech"
                : stop == STOP_SILENT ? "nothing said"
                : stop == STOP_CANCEL ? "cancelled"
                                      : "microphone failed",
            samples * 1000 / RATE);
        if (stop == STOP_CANCEL) {
            return; // the UI is back already
        }
        if (stop == STOP_FAILED) {
            ui_voice_post(session, UI_VOICE_ERROR, UI_VOICE_ERR_NO_SPEECH);
            return;
        }
        if (stop == STOP_SILENT || samples < MIN_RECORD_MS * RATE / 1000) {
            ui_voice_post(session, UI_VOICE_IDLE, UI_VOICE_ERR_NONE); // put down or quiet: just close
            return;
        }
        ui_voice_post(session, UI_VOICE_THINKING, UI_VOICE_ERR_NONE);
        answer_t answer = ask(session, base, samples, id);
        interrupted(session, NULL); // a put-down while the answer played
        if (answer != ANSWER_DONE) {
            return; // stopped (the UI moved on) or failed (the error is shown)
        }
        if (s_put_down) {
            ui_voice_post(session, UI_VOICE_IDLE, UI_VOICE_ERR_NONE);
            return;
        }
        ota_note_activity();
        ui_voice_post(session, UI_VOICE_LISTENING, UI_VOICE_ERR_NONE);
    }
}

static void voice_task(void *arg)
{
    (void)arg;
    voice_msg_t m;
    for (;;) {
        if (xQueueReceive(s_queue, &m, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (m.event == UI_VOICE_PRESS) {
            session_run(m.session);
        } else if (m.event == UI_VOICE_PICKUP) {
            conversation_run(m.session);
        }
    }
}

void voice_start(void)
{
    s_record = heap_caps_malloc(WAV_HEADER + MAX_SAMPLES * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_answer = heap_caps_malloc(MAX_ANSWER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_queue = xQueueCreate(8, sizeof(voice_msg_t));
    if (!s_record || !s_answer || !s_queue ||
        // Stack in PSRAM: internal RAM is scarce and the IoT Hub client needs a contiguous 8 KB for its
        // own task. This task never writes flash, so an external stack is safe.
        xTaskCreatePinnedToCoreWithCaps(voice_task, "voice", TASK_STACK, NULL, TASK_PRIORITY, NULL, TASK_CORE,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGE(TAG, "no memory; voice is off");
        heap_caps_free(s_record);
        heap_caps_free(s_answer);
        s_record = s_answer = NULL;
        if (s_queue) {
            vQueueDelete(s_queue);
            s_queue = NULL;
        }
    }
}
