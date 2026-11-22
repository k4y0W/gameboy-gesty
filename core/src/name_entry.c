#include "name_entry.h"

#include <string.h>

static const char CHAR_GRID[NAME_ENTRY_CHAR_ROWS * NAME_ENTRY_COLS + 1] =
    "ABCDEFGHI"
    "JKLMNOPQR"
    "STUVWXYZ0"
    "123456789";

static const char *const ACTION_LABELS[NAME_ENTRY_ACTION_COLS] = {"SPACJA", "USUN", "OK"};

void name_entry_init(name_entry_t *e)
{
    memset(e, 0, sizeof(*e));
}

name_key_kind_t name_entry_key_kind(int row, int col)
{
    if (row == NAME_ENTRY_CHAR_ROWS) {
        if (col == 0) {
            return NAME_KEY_SPACE;
        }
        if (col == 1) {
            return NAME_KEY_DEL;
        }
        return NAME_KEY_OK;
    }
    return NAME_KEY_CHAR;
}

char name_entry_key_char(int row, int col)
{
    if (row < 0 || row >= NAME_ENTRY_CHAR_ROWS || col < 0 || col >= NAME_ENTRY_COLS) {
        return '\0';
    }
    return CHAR_GRID[row * NAME_ENTRY_COLS + col];
}

const char *name_entry_action_label(int col)
{
    if (col < 0 || col >= NAME_ENTRY_ACTION_COLS) {
        return "";
    }
    return ACTION_LABELS[col];
}

/* Usuwa końcowe spacje; jeśli nic nie zostało, wpisuje domyślny nick "GRACZ". */
static void finalize_name(name_entry_t *e)
{
    while (e->len > 0 && e->text[e->len - 1] == ' ') {
        e->len--;
    }
    e->text[e->len] = '\0';
    if (e->len == 0) {
        static const char fallback[] = "GRACZ";
        memcpy(e->text, fallback, sizeof(fallback));
        e->len = (uint8_t)(sizeof(fallback) - 1);
    }
    e->done = true;
}

static name_result_t append_char(name_entry_t *e, char c)
{
    if (e->len >= NAME_ENTRY_MAX) {
        return NAME_RES_NONE;
    }
    e->text[e->len++] = c;
    e->text[e->len] = '\0';
    return NAME_RES_TYPED;
}

static name_result_t delete_char(name_entry_t *e)
{
    if (e->len == 0) {
        return NAME_RES_NONE;
    }
    e->text[--e->len] = '\0';
    return NAME_RES_DELETED;
}

name_result_t name_entry_handle(name_entry_t *e, name_action_t action)
{
    if (e->done) {
        return NAME_RES_DONE;
    }
    switch (action) {
    case NAME_ACT_LEFT:
        if (e->row == NAME_ENTRY_CHAR_ROWS) {
            e->col = (uint8_t)((e->col + NAME_ENTRY_ACTION_COLS - 1) % NAME_ENTRY_ACTION_COLS);
        } else {
            e->col = (uint8_t)((e->col + NAME_ENTRY_COLS - 1) % NAME_ENTRY_COLS);
        }
        return NAME_RES_MOVED;

    case NAME_ACT_RIGHT:
        if (e->row == NAME_ENTRY_CHAR_ROWS) {
            e->col = (uint8_t)((e->col + 1) % NAME_ENTRY_ACTION_COLS);
        } else {
            e->col = (uint8_t)((e->col + 1) % NAME_ENTRY_COLS);
        }
        return NAME_RES_MOVED;

    case NAME_ACT_UP:
        if (e->row == 0) {
            e->row = NAME_ENTRY_CHAR_ROWS;
            e->col = (uint8_t)(e->col / 3);
        } else if (e->row == NAME_ENTRY_CHAR_ROWS) {
            e->row = NAME_ENTRY_CHAR_ROWS - 1;
            e->col = (uint8_t)(e->col * 3 + 1);
        } else {
            e->row--;
        }
        return NAME_RES_MOVED;

    case NAME_ACT_DOWN:
        if (e->row == NAME_ENTRY_CHAR_ROWS - 1) {
            e->row = NAME_ENTRY_CHAR_ROWS;
            e->col = (uint8_t)(e->col / 3);
        } else if (e->row == NAME_ENTRY_CHAR_ROWS) {
            e->row = 0;
            e->col = (uint8_t)(e->col * 3 + 1);
        } else {
            e->row++;
        }
        return NAME_RES_MOVED;

    case NAME_ACT_SELECT: {
        name_key_kind_t kind = name_entry_key_kind(e->row, e->col);
        if (kind == NAME_KEY_CHAR) {
            return append_char(e, name_entry_key_char(e->row, e->col));
        }
        if (kind == NAME_KEY_SPACE) {
            return append_char(e, ' ');
        }
        if (kind == NAME_KEY_DEL) {
            return delete_char(e);
        }
        finalize_name(e);
        return NAME_RES_DONE;
    }

    case NAME_ACT_BACK:
        if (e->len > 0) {
            return delete_char(e);
        }
        finalize_name(e);
        return NAME_RES_DONE;

    case NAME_ACT_CONFIRM:
        finalize_name(e);
        return NAME_RES_DONE;
    }
    return NAME_RES_NONE;
}
