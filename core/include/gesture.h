/*
 * Klasy gestów i filtr stabilizujący wynik modelu.
 *
 * Kolejność klas musi być taka sama jak GESTURES w tools/gbframe.py,
 * bo jest to kolejność wyjść modelu. Pilnuje tego tools/tests/test_tools.py.
 */
#ifndef GESTURE_H
#define GESTURE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GESTURE_NONE = 0,
    GESTURE_UP = 1,
    GESTURE_DOWN = 2,
    GESTURE_LEFT = 3,
    GESTURE_RIGHT = 4,
    GESTURE_FIST = 5,
    GESTURE_COUNT = 6,
} gesture_t;

typedef struct {
    uint8_t min_confidence;  /* 0..255: poniżej tej wartości klatka nie głosuje */
    uint8_t stable_frames;   /* ile kolejnych zgodnych klatek potwierdza gest */
    gesture_t candidate;
    gesture_t active;
    uint8_t count;
} gesture_filter_t;

void gesture_filter_init(gesture_filter_t *f, uint8_t min_confidence, uint8_t stable_frames);

/*
 * Podaje wynik modelu dla jednej klatki. Zwraca 1 i ustawia *event tylko raz
 * na każde pokazanie gestu. Ten sam gest zadziała ponownie dopiero po
 * opuszczeniu dłoni albo po pokazaniu innego gestu.
 */
int gesture_filter_update(gesture_filter_t *f, gesture_t predicted, uint8_t confidence,
                          gesture_t *event);

#ifdef __cplusplus
}
#endif

#endif
