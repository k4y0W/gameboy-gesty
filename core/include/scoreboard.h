/*
 * Tablica wyników bieżącej sesji: najlepsze wyniki każdej gry od włączenia konsoli.
 * Trzymana w RAM, więc po odłączeniu zasilania zaczyna się od zera.
 */
#ifndef SCOREBOARD_H
#define SCOREBOARD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCOREBOARD_GAMES 2 /* 0 = Snake, 1 = Dino */
#define SCOREBOARD_SIZE 5

typedef struct {
    uint32_t score;
    uint16_t round; /* która to była rozgrywka tej gry w sesji (1, 2, ...) */
} score_entry_t;

typedef struct {
    score_entry_t top[SCOREBOARD_GAMES][SCOREBOARD_SIZE]; /* malejąco */
    uint8_t count[SCOREBOARD_GAMES];
    uint16_t rounds[SCOREBOARD_GAMES];
} scoreboard_t;

void scoreboard_init(scoreboard_t *b);

/*
 * Zapisuje wynik zakończonej rozgrywki. Zwraca miejsce na liście (1 = najlepszy)
 * albo 0, gdy wynik się nie zmieścił. Każde wywołanie liczy się jako kolejna rozgrywka.
 */
int scoreboard_add(scoreboard_t *b, int game, uint32_t score);

/* Najlepszy wynik gry w tej sesji (0, gdy jeszcze nikt nie grał). */
uint32_t scoreboard_best(const scoreboard_t *b, int game);

#ifdef __cplusplus
}
#endif

#endif
