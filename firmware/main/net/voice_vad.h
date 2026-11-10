#pragma once

#include <math.h>
#include <stdbool.h>

#define VAD_SAMPLE_RATE 16000
#define VAD_FRAME_SAMPLES 320
#define VAD_FRAME_MS (VAD_FRAME_SAMPLES * 1000 / VAD_SAMPLE_RATE)
#define VAD_SKIP_MS 200 // the chime, or the tail of the answer, may still ring in the microphones
#define VAD_ABOVE_DB 10.0 // speech: this far above the noise floor ...
#define VAD_MIN_DB (-52.0) // ... and at least this loud
#define VAD_STEADY_DB 2.0 // sustained energy at one level is room noise, not speech
#define VAD_START_FRAMES 5 // net speech frames (20 ms) before the owner counts as talking
#define VAD_END_MS 700 // this much quiet after speech ends the question
#define VAD_NO_SPEECH_MS 6000 // nothing said for this long: the conversation ends
#define VAD_KEEP_MS 300 // silence kept before and after the speech

// Speech detection for one question of a conversation, fed 20 ms frames.
typedef struct {
    double noise_db; // running noise floor
    double previous_db; // last frame, for recognising a sustained change in room noise
    int frames; // frames seen
    int voiced; // net speech frames, 0..2 * VAD_START_FRAMES
    int steady_frames; // consecutive frames within VAD_STEADY_DB
    bool talking; // the owner started speaking
    bool calibrated; // noise floor measured after the chime
    int start; // first sample of the speech
    int last_speech; // sample after the last speech frame
    int quiet_ms; // quiet since the last speech frame
} vad_t;

// One frame of `frames` samples ending at sample `end`, with energy `sum_squares`. True when the question
// is over: speech, then VAD_END_MS of quiet.
static inline bool vad_step(vad_t *v, double sum_squares, int frames, int end)
{
    v->frames++;
    if (v->frames * VAD_FRAME_MS < VAD_SKIP_MS) {
        return false;
    }
    double db =
        sum_squares > 0 && frames > 0 ? 10.0 * log10(sum_squares / frames / (32768.0 * 32768.0)) : -96.0;
    if (!v->calibrated) {
        v->noise_db = db < VAD_MIN_DB ? VAD_MIN_DB : db > -35.0 ? -35.0 : db;
        v->previous_db = db;
        v->calibrated = true;
        return false;
    }
    v->steady_frames = fabs(db - v->previous_db) <= VAD_STEADY_DB ? v->steady_frames + 1 : 0;
    v->previous_db = db;
    bool speech = db > v->noise_db + VAD_ABOVE_DB && db > VAD_MIN_DB;
    if (speech && !v->talking && v->steady_frames >= VAD_START_FRAMES - 1) {
        speech = false;
        v->voiced = 0;
    }
    if (!speech) {
        // Follows the room slowly; a door or a fan raises it over a second or two.
        v->noise_db += 0.05 * (db - v->noise_db);
        v->noise_db = v->noise_db < -80.0 ? -80.0 : v->noise_db > -35.0 ? -35.0 : v->noise_db;
    }
    v->voiced += speech ? 1 : -1;
    v->voiced = v->voiced < 0 ? 0 : v->voiced > 2 * VAD_START_FRAMES ? 2 * VAD_START_FRAMES : v->voiced;
    if (!v->talking && v->voiced >= VAD_START_FRAMES) {
        v->talking = true;
        int back = (VAD_START_FRAMES + 2) * VAD_FRAME_SAMPLES; // the frames that started it
        v->start = end - back > 0 ? end - back : 0;
    }
    if (speech) {
        v->last_speech = end;
        v->quiet_ms = 0;
    } else if (v->talking) {
        v->quiet_ms += frames * 1000 / VAD_SAMPLE_RATE;
    }
    return v->talking && v->quiet_ms >= VAD_END_MS;
}
