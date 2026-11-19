/*
 * Logika gry Snake niezależna od sprzętu: bez wyświetlacza, czasu i alokacji.
 * Wyświetlacz dostaje listę zmienionych pól, więc nie trzeba przerysowywać
 * całego ekranu przez SPI.
 */
#ifndef SNAKE_H
#define SNAKE_H

#include <stdbool.h>
#include <stdint.h>

#include "gesture.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SNAKE_WIDTH 14 /* obok planszy jest panel z podglądem kamery */
#define SNAKE_HEIGHT 14
#define SNAKE_MAX_CELLS (SNAKE_WIDTH * SNAKE_HEIGHT)

typedef enum {
    SNAKE_READY = 0,
    SNAKE_RUNNING,
    SNAKE_PAUSED,
    SNAKE_GAME_OVER,
    SNAKE_WON,
} snake_state_t;

typedef struct {
    int8_t x;
    int8_t y;
} snake_cell_t;

/* Pola do przerysowania po jednym kroku gry. has_* mówi, które są aktualne. */
typedef struct {
    bool moved;
    bool ate;
    bool has_cleared;
    bool has_food;
    snake_cell_t head;
    snake_cell_t cleared;
    snake_cell_t food;
} snake_changes_t;

typedef struct {
    snake_state_t state;
    bool wrap_walls;        /* true: wyjście za ekran wraca z drugiej strony */
    snake_cell_t body[SNAKE_MAX_CELLS]; /* bufor cykliczny, głowa pod indeksem head */
    uint16_t head;
    uint16_t length;
    int8_t dir_x;
    int8_t dir_y;
    int8_t next_x;
    int8_t next_y;
    snake_cell_t food;
    uint16_t score;
    uint32_t rng;
    uint32_t seed;
    uint8_t occupied[SNAKE_HEIGHT][SNAKE_WIDTH];
} snake_t;

void snake_init(snake_t *g, uint32_t seed, bool wrap_walls);

/*
 * Obsługuje gest: kierunki zmieniają ruch węża, a pięść uruchamia grę,
 * pauzuje ją lub restartuje po jej zakończeniu.
 */
void snake_handle_gesture(snake_t *g, gesture_t gesture);

/* Wykonuje jeden krok. Poza stanem SNAKE_RUNNING nic nie zmienia. */
snake_changes_t snake_step(snake_t *g);

#ifdef __cplusplus
}
#endif

#endif
