#ifndef GAME_SCREEN_H
#define GAME_SCREEN_H

#include "hand.h"
#include "snake.h"

/*
 * Pasek wyniku (16 px) na górze, pod nim plansza 14x14 pól po 16 px,
 * a po prawej panel 96 px z podglądem kamery, strefami i kropką w miejscu dłoni.
 */
#define GAME_CELL 16
#define GAME_TOP 16
#define GAME_BOARD_W (SNAKE_WIDTH * GAME_CELL)
#define GAME_PREVIEW 96 /* bok obrazu z kamery */

void game_screen_full(const snake_t *g);
void game_screen_changes(const snake_t *g, const snake_changes_t *c);
void game_screen_status(const snake_t *g);

/* Napis pod komunikatem końca gry, gdy wynik jest najlepszy w tej sesji. */
void game_screen_record(void);
/*
 * Obraz 96x96 (opcjonalnie odbity jak w lustrze) z granicami stref; kropka w miejscu dłoni:
 * zielona dla otwartej dłoni, czerwona dla pięści. hand->x jest już po odbiciu.
 */
void game_screen_preview(const uint8_t *pixels, int mirror, const hand_t *hand, float dead_zone);

/* Prawy panel, gdy gesty są wyłączone: podpowiedź przycisków zamiast podglądu. */
void game_screen_panel_off(void);

/* Pod podglądem: strefa (kierunek) i pewność wykrycia dłoni w procentach. */
void game_screen_gesture(const char *label, int percent);

#endif
