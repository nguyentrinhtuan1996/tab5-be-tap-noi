#pragma once
#include <stdbool.h>
#include "esp_err.h"

/* Events reported from the audio task. The callback runs in the audio task,
 * so the UI must take the display lock before touching LVGL. */
typedef enum {
    AUDIO_EV_PLAY_DONE,      /* value: 1 = played, 0 = file missing/error  */
    AUDIO_EV_REC_LEVEL,      /* value: 0..100 input level while recording  */
    AUDIO_EV_REC_DONE,       /* value: 1 = speech detected, 0 = silence     */
} audio_event_t;

typedef void (*audio_event_cb_t)(audio_event_t ev, int value);

esp_err_t audio_init(audio_event_cb_t cb);
void audio_set_volume(int percent);
int  audio_get_volume(void);

bool audio_busy(void);
void audio_stop(void);

/* All of these return immediately; completion is reported by an event. */
void audio_play_file(const char *path);
void audio_record_child(void);
void audio_play_child(void);
void audio_record_to_file(const char *path);   /* parent voice, WAV 16 kHz mono */

bool audio_child_has_recording(void);
void audio_clear_child_recording(void);
