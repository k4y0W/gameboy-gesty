/*
 * Wspólne typy ekranów konsoli: ustawienia, sterowanie w danej chwili i lista ekranów.
 * Menu i ustawienia obsługują tylko przyciski; w grach działają przyciski zawsze,
 * a gesty dodatkowo, gdy są włączone w ustawieniach.
 */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stdint.h>

#include "gesture.h"
#include "input.h"
#include "scoreboard.h"

/* Paleta jak w klasycznym Game Boyu (RGB565). */
#define GB_LIGHTEST 0x9DE1u
#define GB_LIGHT 0x8D61u
#define GB_DARK 0x3306u
#define GB_DARKEST 0x09C1u

typedef struct {
    bool gestures; /* sterowanie dłonią w grach */
    int volume;    /* 0..BUZZER_MAX_VOLUME */
    bool mirror;   /* odbicie obrazu kamery lewo-prawo */
    bool rotate;   /* obrót obrazu kamery o 180 stopni */
} settings_t;

extern settings_t settings;

/* Wyniki bieżącej sesji (do odłączenia zasilania). Gry: 0 = Snake, 1 = Dino. */
#define GAME_SNAKE 0
#define GAME_DINO 1
extern scoreboard_t scores;

typedef struct {
    input_t buttons;
    bool has_gesture;   /* filtr zatwierdził nowy gest w tej chwili */
    gesture_t gesture;  /* ten gest (kierunek albo pięść) */
    bool hand_found;    /* dłoń widoczna teraz */
    gesture_t zone;     /* strefa dłoni teraz (GESTURE_NONE = środek) */
} controls_t;

typedef enum {
    SCREEN_MENU = 0,
    SCREEN_SETTINGS,
    SCREEN_SNAKE,
    SCREEN_DINO,
    SCREEN_SCORES,
    SCREEN_PHOTO,
    SCREEN_NAME,
} screen_id_t;

/* Kontekst przekazywany z gry do ekranów zdjęcia rekordzisty i wpisywania nicku. */
typedef struct {
    int game;              /* GAME_SNAKE lub GAME_DINO */
    int place;             /* pozycja 1..SCOREBOARD_SIZE */
    screen_id_t return_to; /* ekran końca gry po zapisaniu nicku */
    bool is_record;        /* true dla nowego rekordu sesji (miejsce 1, wynik > 0) */
    bool returning;        /* true przy powrocie z SCREEN_NAME na ekran końca gry */
} record_ctx_t;

extern record_ctx_t record_ctx;

/* Każdy ekran: enter rysuje go od zera, update zwraca ekran na następny krok. */
void menu_enter(void);
screen_id_t menu_update(uint32_t now, const controls_t *c);
void settings_enter(void);
screen_id_t settings_update(uint32_t now, const controls_t *c);
void scores_enter(void);
screen_id_t scores_update(uint32_t now, const controls_t *c);
void snake_screen_enter(uint32_t now);
screen_id_t snake_screen_update(uint32_t now, const controls_t *c);
void dino_screen_enter(uint32_t now);
screen_id_t dino_screen_update(uint32_t now, const controls_t *c);
void photo_screen_enter(uint32_t now);
void photo_screen_frame(const uint8_t *pixels);
screen_id_t photo_screen_update(uint32_t now, const controls_t *c);
void name_screen_enter(uint32_t now);
screen_id_t name_screen_update(uint32_t now, const controls_t *c);

#endif
