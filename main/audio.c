/*
 * Audio for "Bé tập nói": WAV playback from SD, and voice recording with a
 * simple energy-based voice activity detector, so a small child does not have
 * to press "stop": recording ends by itself shortly after the child stops talking.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_codec_dev.h"
#include "bsp/esp-bsp.h"
#include "audio.h"

static const char *TAG = "audio";

#define SAMPLE_RATE        16000
#define FRAME_SAMPLES      320                    /* 20 ms */
#define MAX_REC_SECONDS    8
#define MAX_REC_SAMPLES    (SAMPLE_RATE * MAX_REC_SECONDS)
#define PLAY_CHUNK_BYTES   4096

/* VAD tuning (frames of 20 ms) */
#define VAD_MIN_THRESHOLD  500      /* RMS on int16 scale */
#define VAD_START_FRAMES   3        /* 60 ms above threshold = speech started   */
#define VAD_END_FRAMES     40       /* 800 ms of quiet after speech = finished  */
#define VAD_NO_SPEECH_FRAMES 250    /* 5 s with nothing = give up               */
#define VAD_PAD_FRAMES     8        /* keep 160 ms before/after the speech      */
#define MIC_GAIN_DB        36.0f

typedef enum { CMD_PLAY_FILE, CMD_PLAY_CHILD, CMD_REC_CHILD, CMD_REC_FILE } cmd_type_t;
typedef struct { cmd_type_t type; char path[160]; } cmd_t;

static esp_codec_dev_handle_t s_spk;
static esp_codec_dev_handle_t s_mic;
static QueueHandle_t s_queue;
static audio_event_cb_t s_cb;
static volatile bool s_stop;
static volatile bool s_busy;
static int s_volume = 70;

static int16_t *s_rec;           /* scratch buffer for recording (PSRAM) */
static int16_t *s_child;         /* last child recording, trimmed         */
static size_t   s_child_len;     /* samples                               */

static void emit(audio_event_t ev, int v) { if (s_cb) s_cb(ev, v); }

/* ---------- WAV ---------- */

typedef struct { uint16_t channels; uint32_t rate; uint16_t bits; uint32_t data_size; } wav_info_t;

static bool wav_read_header(FILE *f, wav_info_t *wi)
{
    uint8_t hdr[12];
    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) {
        return false;
    }
    bool have_fmt = false;
    for (;;) {
        uint8_t ch[8];
        if (fread(ch, 1, 8, f) != 8) return false;
        uint32_t sz = ch[4] | ch[5] << 8 | ch[6] << 16 | (uint32_t)ch[7] << 24;
        if (!memcmp(ch, "fmt ", 4)) {
            uint8_t fmt[16];
            if (sz < 16 || fread(fmt, 1, 16, f) != 16) return false;
            uint16_t format = fmt[0] | fmt[1] << 8;
            wi->channels = fmt[2] | fmt[3] << 8;
            wi->rate = fmt[4] | fmt[5] << 8 | fmt[6] << 16 | (uint32_t)fmt[7] << 24;
            wi->bits = fmt[14] | fmt[15] << 8;
            if (format != 1 && format != 0xFFFE) return false;  /* PCM only */
            fseek(f, sz - 16 + (sz & 1), SEEK_CUR);
            have_fmt = true;
        } else if (!memcmp(ch, "data", 4)) {
            wi->data_size = sz;
            return have_fmt;
        } else {
            fseek(f, sz + (sz & 1), SEEK_CUR);
        }
    }
}

static void wav_write_header(FILE *f, uint32_t data_bytes)
{
    uint32_t rate = SAMPLE_RATE, byte_rate = SAMPLE_RATE * 2, riff = 36 + data_bytes, fmt_sz = 16;
    uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f); fwrite(&fmt_sz, 4, 1, f);
    fwrite(&pcm, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f);
    fwrite(&byte_rate, 4, 1, f); fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data_bytes, 4, 1, f);
}

/* ---------- playback ---------- */

static bool spk_open(uint32_t rate, uint8_t channels, uint8_t bits)
{
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = rate, .channel = channels, .bits_per_sample = bits,
    };
    if (esp_codec_dev_open(s_spk, &fs) != ESP_CODEC_DEV_OK) return false;
    esp_codec_dev_set_out_vol(s_spk, s_volume);
    return true;
}

static bool play_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { ESP_LOGW(TAG, "missing %s", path); return false; }
    wav_info_t wi = {0};
    if (!wav_read_header(f, &wi) || wi.bits != 16) {
        ESP_LOGW(TAG, "unsupported wav %s", path);
        fclose(f);
        return false;
    }
    uint8_t *buf = heap_caps_malloc(PLAY_CHUNK_BYTES, MALLOC_CAP_DEFAULT);
    bool ok = buf && spk_open(wi.rate, wi.channels, wi.bits);
    uint32_t left = wi.data_size;
    while (ok && left > 0 && !s_stop) {
        size_t n = fread(buf, 1, left < PLAY_CHUNK_BYTES ? left : PLAY_CHUNK_BYTES, f);
        if (n == 0) break;
        esp_codec_dev_write(s_spk, buf, n);
        left -= n;
    }
    if (ok) esp_codec_dev_close(s_spk);
    free(buf);
    fclose(f);
    return ok;
}

static bool play_child(void)
{
    if (!s_child_len || !spk_open(SAMPLE_RATE, 1, 16)) return false;
    const size_t chunk = PLAY_CHUNK_BYTES / 2;
    for (size_t i = 0; i < s_child_len && !s_stop; i += chunk) {
        size_t n = s_child_len - i < chunk ? s_child_len - i : chunk;
        esp_codec_dev_write(s_spk, s_child + i, n * 2);
    }
    esp_codec_dev_close(s_spk);
    return true;
}

/* ---------- recording with VAD ---------- */

static int frame_rms(const int16_t *s, int n)
{
    int64_t mean = 0;
    for (int i = 0; i < n; i++) mean += s[i];
    mean /= n;
    uint64_t acc = 0;
    for (int i = 0; i < n; i++) { int32_t v = s[i] - mean; acc += (int64_t)v * v; }
    return (int)sqrtf((float)acc / n);
}

/* Records into s_rec. Returns true if speech was found; start and end are sample offsets. */
static bool record_vad(size_t *start, size_t *end)
{
    esp_codec_dev_sample_info_t fs = {
        .sample_rate = SAMPLE_RATE, .channel = 1, .bits_per_sample = 16,
        .mclk_multiple = I2S_MCLK_MULTIPLE_384,
    };
    if (esp_codec_dev_open(s_mic, &fs) != ESP_CODEC_DEV_OK) return false;
    esp_codec_dev_set_in_gain(s_mic, MIC_GAIN_DB);

    int noise = 0, frames = 0, loud_run = 0, quiet_run = 0;
    int speech_start = -1, last_voiced = -1;
    const int max_frames = MAX_REC_SAMPLES / FRAME_SAMPLES;

    while (frames < max_frames && !s_stop) {
        int16_t *fr = s_rec + frames * FRAME_SAMPLES;
        if (esp_codec_dev_read(s_mic, fr, FRAME_SAMPLES * 2) != ESP_CODEC_DEV_OK) break;
        int rms = frame_rms(fr, FRAME_SAMPLES);

        /* The first 200 ms set the room's noise floor; it adapts slowly afterwards. */
        if (frames < 10) noise = frames == 0 ? rms : (noise * frames + rms) / (frames + 1);
        else if (speech_start < 0 && rms < noise * 2) noise = (noise * 31 + rms) / 32;
        int thr = noise * 3 > VAD_MIN_THRESHOLD ? noise * 3 : VAD_MIN_THRESHOLD;

        int level = rms * 100 / 6000;
        emit(AUDIO_EV_REC_LEVEL, level > 100 ? 100 : level);

        if (frames >= 10) {
            if (rms > thr) {
                loud_run++; quiet_run = 0; last_voiced = frames;
                if (speech_start < 0 && loud_run >= VAD_START_FRAMES) {
                    speech_start = frames - VAD_START_FRAMES + 1;
                }
            } else {
                loud_run = 0;
                if (rms < thr * 7 / 10) quiet_run++;
            }
            if (speech_start >= 0 && quiet_run >= VAD_END_FRAMES) { frames++; break; }
            if (speech_start < 0 && frames >= VAD_NO_SPEECH_FRAMES) { frames++; break; }
        }
        frames++;
    }
    esp_codec_dev_close(s_mic);
    emit(AUDIO_EV_REC_LEVEL, 0);

    if (speech_start < 0) return false;
    int a = speech_start - VAD_PAD_FRAMES; if (a < 0) a = 0;
    int b = last_voiced + 1 + VAD_PAD_FRAMES; if (b > frames) b = frames;
    *start = (size_t)a * FRAME_SAMPLES;
    *end = (size_t)b * FRAME_SAMPLES;
    return true;
}

/* Gentle normalisation so quiet voices are audible on playback. */
static void normalise(int16_t *s, size_t n)
{
    int peak = 1;
    for (size_t i = 0; i < n; i++) { int v = abs(s[i]); if (v > peak) peak = v; }
    float g = 20000.0f / peak;
    if (g > 6.0f) g = 6.0f;
    if (g <= 1.05f) return;
    for (size_t i = 0; i < n; i++) s[i] = (int16_t)(s[i] * g);
}

/* ---------- task ---------- */

static void audio_task(void *arg)
{
    cmd_t cmd;
    for (;;) {
        if (xQueueReceive(s_queue, &cmd, portMAX_DELAY) != pdTRUE) continue;
        s_busy = true;
        s_stop = false;
        switch (cmd.type) {
        case CMD_PLAY_FILE:
            emit(AUDIO_EV_PLAY_DONE, play_file(cmd.path));
            break;
        case CMD_PLAY_CHILD:
            emit(AUDIO_EV_PLAY_DONE, play_child());
            break;
        case CMD_REC_CHILD:
        case CMD_REC_FILE: {
            size_t a = 0, b = 0;
            bool speech = record_vad(&a, &b);
            if (speech) {
                normalise(s_rec + a, b - a);
                if (cmd.type == CMD_REC_CHILD) {
                    memcpy(s_child, s_rec + a, (b - a) * 2);
                    s_child_len = b - a;
                } else {
                    FILE *f = fopen(cmd.path, "wb");
                    if (f) {
                        wav_write_header(f, (b - a) * 2);
                        fwrite(s_rec + a, 2, b - a, f);
                        fclose(f);
                        ESP_LOGI(TAG, "saved %s (%u ms)", cmd.path, (unsigned)((b - a) / 16));
                    } else {
                        ESP_LOGE(TAG, "cannot write %s", cmd.path);
                        speech = false;
                    }
                }
            }
            emit(AUDIO_EV_REC_DONE, speech);
            break;
        }
        }
        s_busy = false;
    }
}

static void send(cmd_type_t t, const char *path)
{
    cmd_t c = { .type = t };
    if (path) strlcpy(c.path, path, sizeof(c.path));
    audio_stop();
    xQueueSend(s_queue, &c, 0);
}

esp_err_t audio_init(audio_event_cb_t cb)
{
    s_cb = cb;
    s_spk = bsp_audio_codec_speaker_init();
    s_mic = bsp_audio_codec_microphone_init();
    if (!s_spk || !s_mic) return ESP_FAIL;

    s_rec = heap_caps_malloc(MAX_REC_SAMPLES * 2, MALLOC_CAP_SPIRAM);
    s_child = heap_caps_malloc(MAX_REC_SAMPLES * 2, MALLOC_CAP_SPIRAM);
    if (!s_rec || !s_child) return ESP_ERR_NO_MEM;

    s_queue = xQueueCreate(4, sizeof(cmd_t));
    xTaskCreate(audio_task, "audio", 6144, NULL, 6, NULL);
    return ESP_OK;
}

void audio_set_volume(int percent) { s_volume = percent; }
int  audio_get_volume(void) { return s_volume; }
bool audio_busy(void) { return s_busy || uxQueueMessagesWaiting(s_queue); }

void audio_stop(void)
{
    xQueueReset(s_queue);
    s_stop = true;
    /* wait briefly for the current job to finish */
    for (int i = 0; i < 50 && s_busy; i++) vTaskDelay(pdMS_TO_TICKS(10));
}

void audio_play_file(const char *path) { send(CMD_PLAY_FILE, path); }
void audio_play_child(void) { send(CMD_PLAY_CHILD, NULL); }
void audio_record_child(void) { send(CMD_REC_CHILD, NULL); }
void audio_record_to_file(const char *path) { send(CMD_REC_FILE, path); }
bool audio_child_has_recording(void) { return s_child_len > 0; }
void audio_clear_child_recording(void) { s_child_len = 0; }
