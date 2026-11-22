/*
 * Logika klawiatury ekranowej (bez zależności od sprzętu):
 * - wiersze 0..3: 9 kolumn z literami A-Z i cyframi 0-9 (36 znaków),
 * - wiersz 4: 3 szerokie przyciski akcji: SPACJA (0), USUN (1), OK (2).
 * Kursor zawija się na brzegach, nick ma maksymalnie 8 znaków; pusty po OK daje "GRACZ".
 */
#ifndef NAME_ENTRY_H
#define NAME_ENTRY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NAME_ENTRY_MAX 8
#define NAME_ENTRY_COLS 9
#define NAME_ENTRY_CHAR_ROWS 4
#define NAME_ENTRY_ROWS 5
#define NAME_ENTRY_ACTION_COLS 3

typedef enum {
    NAME_KEY_CHAR = 0,
    NAME_KEY_SPACE,
    NAME_KEY_DEL,
    NAME_KEY_OK,
} name_key_kind_t;

typedef enum {
    NAME_ACT_UP = 0,
    NAME_ACT_DOWN,
    NAME_ACT_LEFT,
    NAME_ACT_RIGHT,
    NAME_ACT_SELECT,  /* A: wpisz znak / wykonaj USUN / OK */
    NAME_ACT_BACK,    /* B: usuń ostatni znak; przy pustym kończy jako GRACZ */
    NAME_ACT_CONFIRM, /* START: zatwierdź od razu */
} name_action_t;

typedef enum {
    NAME_RES_NONE = 0,
    NAME_RES_MOVED,
    NAME_RES_TYPED,
    NAME_RES_DELETED,
    NAME_RES_DONE,
} name_result_t;

typedef struct {
    char text[NAME_ENTRY_MAX + 1];
    uint8_t len;
    uint8_t row; /* 0..3 = znaki, 4 = rząd akcji (SPACJA / USUN / OK) */
    uint8_t col; /* 0..8 w wierszach 0..3, 0..2 w wierszu 4 */
    bool done;
} name_entry_t;

void name_entry_init(name_entry_t *e);

/* Przetwarza jedną akcję przycisku i zwraca co się zmieniło. */
name_result_t name_entry_handle(name_entry_t *e, name_action_t action);

/* Rodzaj i znak klawisza w danej komórce (dla wiersza 4 col = 0..2). */
name_key_kind_t name_entry_key_kind(int row, int col);
char name_entry_key_char(int row, int col);
const char *name_entry_action_label(int col);

#ifdef __cplusplus
}
#endif

#endif
