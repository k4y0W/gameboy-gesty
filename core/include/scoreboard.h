/*
 * Tablica wyników bieżącej sesji: najlepsze wyniki każdej gry od włączenia konsoli,
 * nicki graczy z listy top 5 oraz miniatura zdjęcia aktualnego rekordzisty.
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
#define SCOREBOARD_NAME_MAX 8
#define SCOREBOARD_PHOTO_SRC 96
#define SCOREBOARD_PHOTO_SIZE 48

typedef struct {
    uint32_t score;
    uint16_t round;                      /* która to była rozgrywka tej gry w sesji (1, 2, ...) */
    char name[SCOREBOARD_NAME_MAX + 1];  /* nick gracza (pusty łańcuch, gdy brak) */
} score_entry_t;

typedef struct {
    score_entry_t top[SCOREBOARD_GAMES][SCOREBOARD_SIZE]; /* malejąco */
    uint8_t count[SCOREBOARD_GAMES];
    uint16_t rounds[SCOREBOARD_GAMES];
    uint8_t record_photo[SCOREBOARD_GAMES][SCOREBOARD_PHOTO_SIZE * SCOREBOARD_PHOTO_SIZE];
    uint8_t has_photo[SCOREBOARD_GAMES];
} scoreboard_t;

void scoreboard_init(scoreboard_t *b);

/*
 * Zapisuje wynik zakończonej rozgrywki. Zwraca miejsce na liście (1 = najlepszy)
 * albo 0, gdy wynik się nie zmieścił. Każde wywołanie liczy się jako kolejna rozgrywka.
 * Przy nowym rekordzie (miejsce 1, wynik > 0) czyści poprzednie zdjęcie rekordzisty.
 */
int scoreboard_add(scoreboard_t *b, int game, uint32_t score);

/* Ustawia nick przy wpisie na pozycji place (1..count); przycina do SCOREBOARD_NAME_MAX. */
void scoreboard_set_name(scoreboard_t *b, int game, int place, const char *name);

/* Skaluje klatkę 96x96 (skala szarości) do miniatury 48x48 przez uśrednianie bloków 2x2. */
void scoreboard_downsample_photo(const uint8_t src[SCOREBOARD_PHOTO_SRC * SCOREBOARD_PHOTO_SRC],
                                 uint8_t dst[SCOREBOARD_PHOTO_SIZE * SCOREBOARD_PHOTO_SIZE]);

/* Zapisuje przeskalowane zdjęcie aktualnego rekordzisty gry. */
void scoreboard_set_photo(scoreboard_t *b, int game,
                          const uint8_t src96[SCOREBOARD_PHOTO_SRC * SCOREBOARD_PHOTO_SRC]);

/* Usuwa zdjęcie rekordzisty danej gry (np. gdy gracz pominął zdjęcie). */
void scoreboard_clear_photo(scoreboard_t *b, int game);

/* Najlepszy wynik gry w tej sesji (0, gdy jeszcze nikt nie grał). */
uint32_t scoreboard_best(const scoreboard_t *b, int game);

#ifdef __cplusplus
}
#endif

#endif
