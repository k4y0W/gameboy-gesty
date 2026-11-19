#ifndef GAME_SCREEN_H
#define GAME_SCREEN_H

#include "snake.h"

/*
 * Pasek wyniku (16 px) na górze, pod nim plansza 14x14 pól po 16 px,
 * a po prawej panel 96 px z podglądem kamery i rozpoznanym gestem.
 */
#define GAME_CELL 16
#define GAME_TOP 16
#define GAME_BOARD_W (SNAKE_WIDTH * GAME_CELL)

void game_screen_full(const snake_t *g);
void game_screen_changes(const snake_t *g, const snake_changes_t *c);
void game_screen_status(const snake_t *g);
void game_screen_preview(const uint8_t *pixels, uint16_t w, uint16_t h);
void game_screen_gesture(const char *label, int percent);

#endif
