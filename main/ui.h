#pragma once
#include "audio.h"

/* Call with the display lock held. */
void ui_start(void);

/* Safe to call from any task (the audio task uses it). */
void ui_post_audio_event(audio_event_t ev, int value);
