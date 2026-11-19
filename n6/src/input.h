/*
 * Przyciski konsoli i klawiatura Maca jako jedno źródło sterowania.
 *
 * Przyciski (tact switch 12x12, 4 nóżki): jedna para nóżek do pinu, druga do GND.
 * Piny mają podciąganie do 3,3 V, więc naciśnięcie daje stan niski.
 * Piny według schematu płytki konsoli:
 *   GORA  A0  PF5      A      D2  PD0
 *   DOL   A1  PC10     B      D4  PE0
 *   LEWO  A2  PF6      START  D5  PE10
 *   PRAWO A3  PA2
 * Klawiatura (tools/keys.py): W A S D, spacja lub J = A, K = B, Enter = START.
 * Niebieski przycisk USER na Nucleo: krótko = DOL, pół sekundy = A, 1,5 s = B.
 */
#ifndef INPUT_H
#define INPUT_H

#include <stdint.h>

enum {
    BTN_UP = 1u << 0,
    BTN_DOWN = 1u << 1,
    BTN_LEFT = 1u << 2,
    BTN_RIGHT = 1u << 3,
    BTN_A = 1u << 4,
    BTN_B = 1u << 5,
    BTN_START = 1u << 6,
};

typedef struct {
    uint8_t pressed; /* naciśnięte od poprzedniego wywołania */
    uint8_t held;    /* trzymane teraz */
    char key;        /* inny klawisz z Maca (np. 'm', 'r'), 0 gdy brak */
} input_t;

void input_init(void);
input_t input_poll(uint32_t now_ms);

#endif
