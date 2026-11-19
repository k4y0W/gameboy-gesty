/*
 * Dłoń jako joystick: z mapy wyników detektora (siatka pól z szansą na tło,
 * dłoń i pięść) wyznacza położenie dłoni, a z położenia kierunek w grze.
 * Bez sprzętu, więc testowane na komputerze w core/tests.
 */
#ifndef HAND_H
#define HAND_H

#include <stdbool.h>
#include <stdint.h>

#include "gesture.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HAND_MAX_CELLS 256

typedef struct {
    bool found;
    bool fist;
    float x;     /* środek dłoni: 0 lewy, 1 prawy brzeg obrazu */
    float y;     /* 0 góra, 1 dół */
    float score; /* szansa, że w najlepszym polu jest dłoń, 0..1 */
} hand_t;

/*
 * grid: height x width pól po 3 wartości int8 (tło, dłoń, pięść), przed softmaksem.
 * Dłoń jest wykryta, gdy w którymś polu szansa na dłoń lub pięść >= threshold.
 * Położenie to średnia z sąsiednich pól ważona tą szansą, więc zmienia się płynnie,
 * a nie skokami co pole.
 */
hand_t hand_detect(const int8_t *grid, int height, int width, int32_t zero_point, float scale,
                   float threshold);

/*
 * Strefy jak na krzyżaku: kwadrat na środku (połowa boku = dead_zone) nic nie robi,
 * poza nim wygrywa oś z większym wychyleniem. Zwraca GESTURE_NONE dla środka.
 */
gesture_t hand_zone(float x, float y, float dead_zone);

#ifdef __cplusplus
}
#endif

#endif
