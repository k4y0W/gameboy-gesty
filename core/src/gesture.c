#include "gesture.h"

void gesture_filter_init(gesture_filter_t *f, uint8_t min_confidence, uint8_t stable_frames)
{
    f->min_confidence = min_confidence;
    f->stable_frames = stable_frames == 0 ? 1 : stable_frames;
    f->candidate = GESTURE_NONE;
    f->active = GESTURE_NONE;
    f->count = 0;
}

int gesture_filter_update(gesture_filter_t *f, gesture_t predicted, uint8_t confidence,
                          gesture_t *event)
{
    if (confidence < f->min_confidence) {
        f->count = 0;
        return 0;
    }

    if (predicted != f->candidate || f->count == 0) {
        f->candidate = predicted;
        f->count = 1;
    } else if (f->count < f->stable_frames) {
        f->count++;
    }

    if (f->count < f->stable_frames || f->candidate == f->active) {
        return 0;
    }

    f->active = f->candidate;
    if (f->active == GESTURE_NONE) {
        return 0;
    }
    *event = f->active;
    return 1;
}
