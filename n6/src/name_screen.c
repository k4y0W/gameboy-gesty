/*
 * Klawiatura ekranowa do wpisywania nicku (jak na telewizorze).
 * Przy każdym ruchu kursora przerysowujemy tylko stare i nowe podświetlone pole,
 * a przy wpisaniu/usunięciu tylko linię z nickiem — dzięki temu SPI nie zwalnia.
 */
#include <string.h>

#include "app.h"
#include "buzzer.h"
#include "lcd.h"
#include "name_entry.h"

#define GRID_X 17
#define GRID_Y 70
#define KEY_W 30
#define KEY_H 22
#define STEP_X 32
#define STEP_Y 25
#define ACT_W 94
#define ACT_H 24
#define ACT_STEP 96

#define BOX_X 64
#define BOX_Y 32
#define BOX_W 192
#define BOX_H 28
#define NICK_X 96
#define NICK_Y 39
#define SLOT_STEP 16

#define BLINK_MS 350u

static name_entry_t entry;
static bool cursor_on;
static uint32_t last_blink;

static void draw_centered(int y, const char *text, uint8_t scale, uint16_t fg, uint16_t bg)
{
    int width = (int)strlen(text) * 6 * scale;
    lcd_draw_text_scaled((uint16_t)((LCD_WIDTH - width) / 2), (uint16_t)y, text, fg, bg, scale);
}

static void draw_key(int row, int col, bool selected)
{
    uint16_t bg = selected ? GB_DARKEST : GB_LIGHT;
    uint16_t fg = selected ? GB_LIGHTEST : GB_DARKEST;

    if (row == NAME_ENTRY_CHAR_ROWS) {
        uint16_t x = (uint16_t)(GRID_X + col * ACT_STEP);
        uint16_t y = (uint16_t)(GRID_Y + row * STEP_Y);
        const char *label = name_entry_action_label(col);
        int text_w = (int)strlen(label) * 12;
        lcd_fill_rect(x, y, ACT_W, ACT_H, bg);
        lcd_draw_text((uint16_t)(x + (ACT_W - text_w) / 2), (uint16_t)(y + 5), label, fg, bg);
        return;
    }

    uint16_t x = (uint16_t)(GRID_X + col * STEP_X);
    uint16_t y = (uint16_t)(GRID_Y + row * STEP_Y);
    char label[2] = {name_entry_key_char(row, col), '\0'};
    lcd_fill_rect(x, y, KEY_W, KEY_H, bg);
    lcd_draw_text((uint16_t)(x + 9), (uint16_t)(y + 4), label, fg, bg);
}

static void draw_cursor_bar(bool visible)
{
    if (entry.len >= NAME_ENTRY_MAX) {
        return;
    }
    uint16_t x = (uint16_t)(NICK_X + entry.len * SLOT_STEP);
    lcd_fill_rect(x, NICK_Y + 15, 12, 3, visible ? GB_DARKEST : GB_LIGHTEST);
}

static void draw_nick_line(void)
{
    lcd_fill_rect(BOX_X + 2, BOX_Y + 2, BOX_W - 4, BOX_H - 4, GB_LIGHTEST);
    for (int i = 0; i < NAME_ENTRY_MAX; i++) {
        uint16_t x = (uint16_t)(NICK_X + i * SLOT_STEP);
        if (i < entry.len) {
            char ch[2] = {entry.text[i], '\0'};
            lcd_draw_text(x, NICK_Y, ch, GB_DARKEST, GB_LIGHTEST);
        } else {
            lcd_fill_rect(x + 2, NICK_Y + 15, 8, 1, GB_DARK);
        }
    }
    draw_cursor_bar(cursor_on);
}

void name_screen_enter(uint32_t now)
{
    name_entry_init(&entry);
    cursor_on = true;
    last_blink = now;

    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, GB_LIGHTEST);
    lcd_fill_rect(0, 0, LCD_WIDTH, 6, GB_DARK);
    draw_centered(10, record_ctx.is_record ? "REKORD! WPISZ NICK" : "TOP 5! WPISZ NICK", 2, GB_DARKEST, GB_LIGHTEST);

    /* Ramka pola z wpisywanym nickiem. */
    lcd_fill_rect(BOX_X, BOX_Y, BOX_W, 2, GB_DARKEST);
    lcd_fill_rect(BOX_X, BOX_Y + BOX_H - 2, BOX_W, 2, GB_DARKEST);
    lcd_fill_rect(BOX_X, BOX_Y, 2, BOX_H, GB_DARKEST);
    lcd_fill_rect(BOX_X + BOX_W - 2, BOX_Y, 2, BOX_H, GB_DARKEST);
    draw_nick_line();

    for (int r = 0; r < NAME_ENTRY_CHAR_ROWS; r++) {
        for (int c = 0; c < NAME_ENTRY_COLS; c++) {
            draw_key(r, c, r == entry.row && c == entry.col);
        }
    }
    for (int c = 0; c < NAME_ENTRY_ACTION_COLS; c++) {
        draw_key(NAME_ENTRY_CHAR_ROWS, c, entry.row == NAME_ENTRY_CHAR_ROWS && c == entry.col);
    }

    draw_centered(204, "A: WPISZ   B: USUN   START: OK", 1, GB_DARK, GB_LIGHTEST);
    draw_centered(218, "PUSTY NICK = GRACZ", 1, GB_DARK, GB_LIGHTEST);
}

static bool map_button_action(uint8_t pressed, name_action_t *out)
{
    if (pressed & BTN_UP) {
        *out = NAME_ACT_UP;
        return true;
    }
    if (pressed & BTN_DOWN) {
        *out = NAME_ACT_DOWN;
        return true;
    }
    if (pressed & BTN_LEFT) {
        *out = NAME_ACT_LEFT;
        return true;
    }
    if (pressed & BTN_RIGHT) {
        *out = NAME_ACT_RIGHT;
        return true;
    }
    if (pressed & BTN_A) {
        *out = NAME_ACT_SELECT;
        return true;
    }
    if (pressed & BTN_B) {
        *out = NAME_ACT_BACK;
        return true;
    }
    if (pressed & BTN_START) {
        *out = NAME_ACT_CONFIRM;
        return true;
    }
    return false;
}

screen_id_t name_screen_update(uint32_t now, const controls_t *c)
{
    if (now - last_blink >= BLINK_MS) {
        last_blink = now;
        cursor_on = !cursor_on;
        draw_cursor_bar(cursor_on);
    }

    name_action_t action;
    if (!map_button_action(c->buttons.pressed, &action)) {
        return SCREEN_NAME;
    }

    int old_row = entry.row;
    int old_col = entry.col;
    name_result_t res = name_entry_handle(&entry, action);

    switch (res) {
    case NAME_RES_MOVED:
        draw_key(old_row, old_col, false);
        draw_key(entry.row, entry.col, true);
        buzzer_play(SOUND_MOVE);
        break;
    case NAME_RES_TYPED:
        cursor_on = true;
        last_blink = now;
        draw_nick_line();
        buzzer_play(SOUND_SELECT);
        break;
    case NAME_RES_DELETED:
        cursor_on = true;
        last_blink = now;
        draw_nick_line();
        buzzer_play(SOUND_BACK);
        break;
    case NAME_RES_DONE:
        scoreboard_set_name(&scores, record_ctx.game, record_ctx.place, entry.text);
        buzzer_play(SOUND_SELECT);
        record_ctx.returning = true;
        return record_ctx.return_to;
    case NAME_RES_NONE:
        break;
    }
    return SCREEN_NAME;
}
