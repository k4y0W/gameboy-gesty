/* Rysowanie Snake'a: pełny ekran tylko przy zmianie stanu, w trakcie gry same zmienione pola. */
#include "game_screen.h"

#include <stdio.h>

#include "lcd.h"

#define COLOR_BOARD 0x0000u
#define COLOR_BAR 0x2104u
#define COLOR_SNAKE 0x07E0u
#define COLOR_HEAD 0xAFE5u
#define COLOR_FOOD 0xF800u
#define COLOR_TEXT 0xFFFFu
#define COLOR_HINT 0xFFE0u

static void draw_cell(snake_cell_t cell, uint16_t color)
{
    /* Jeden piksel odstępu między polami, żeby wąż był czytelny. */
    lcd_fill_rect((uint16_t)(cell.x * GAME_CELL), (uint16_t)(GAME_TOP + cell.y * GAME_CELL), GAME_CELL - 1,
                  GAME_CELL - 1, color);
}

static void clear_cell(snake_cell_t cell)
{
    lcd_fill_rect((uint16_t)(cell.x * GAME_CELL), (uint16_t)(GAME_TOP + cell.y * GAME_CELL), GAME_CELL, GAME_CELL,
                  COLOR_BOARD);
}

static void draw_message(const char *line1, const char *line2)
{
    enum { CHAR_W = 12 };
    int len1 = 0;
    int len2 = 0;
    while (line1[len1] != '\0') {
        len1++;
    }
    while (line2[len2] != '\0') {
        len2++;
    }
    lcd_draw_text((uint16_t)((GAME_BOARD_W - len1 * CHAR_W) / 2), 100, line1, COLOR_HINT, COLOR_BOARD);
    lcd_draw_text((uint16_t)((GAME_BOARD_W - len2 * CHAR_W) / 2), 124, line2, COLOR_TEXT, COLOR_BOARD);
}

void game_screen_full(const snake_t *g)
{
    lcd_fill_rect(0, 0, LCD_WIDTH, GAME_TOP, COLOR_BAR);
    lcd_fill_rect(0, GAME_TOP, GAME_BOARD_W, LCD_HEIGHT - GAME_TOP, COLOR_BOARD);
    lcd_fill_rect(GAME_BOARD_W, GAME_TOP, LCD_WIDTH - GAME_BOARD_W, LCD_HEIGHT - GAME_TOP, COLOR_BAR);
    for (uint16_t i = 0; i < g->length; i++) {
        uint16_t index = (uint16_t)((g->head + SNAKE_MAX_CELLS - i) % SNAKE_MAX_CELLS);
        draw_cell(g->body[index], i == 0 ? COLOR_HEAD : COLOR_SNAKE);
    }
    if (g->state != SNAKE_WON) {
        draw_cell(g->food, COLOR_FOOD);
    }

    switch (g->state) {
    case SNAKE_READY:
        draw_message("SNAKE", "A/PIESC: START");
        break;
    case SNAKE_PAUSED:
        draw_message("PAUZA", "A: DALEJ B: MENU");
        break;
    case SNAKE_GAME_OVER:
        draw_message("KONIEC", "A: OD NOWA");
        break;
    case SNAKE_WON:
        draw_message("WYGRANA", "A: OD NOWA");
        break;
    case SNAKE_RUNNING:
        break;
    }
}

void game_screen_changes(const snake_t *g, const snake_changes_t *c)
{
    if (!c->moved) {
        return;
    }
    if (c->has_cleared) {
        clear_cell(c->cleared);
    }
    if (g->length > 1) {
        /* Poprzednia głowa staje się zwykłym fragmentem ciała. */
        uint16_t previous = (uint16_t)((g->head + SNAKE_MAX_CELLS - 1) % SNAKE_MAX_CELLS);
        draw_cell(g->body[previous], COLOR_SNAKE);
    }
    draw_cell(c->head, COLOR_HEAD);
    if (c->has_food) {
        draw_cell(c->food, COLOR_FOOD);
    }
}

void game_screen_record(void)
{
    lcd_draw_text((uint16_t)((GAME_BOARD_W - 13 * 12) / 2), 148, "REKORD SESJI!", COLOR_FOOD, COLOR_BOARD);
}

void game_screen_status(const snake_t *g)
{
    char text[16];
    snprintf(text, sizeof(text), "WYNIK %-4u", (unsigned)g->score);
    lcd_draw_text(4, 1, text, COLOR_TEXT, COLOR_BAR);
}

/* Przerywana linia: na przemian biała i czarna, widoczna na jasnym i ciemnym tle. */
static uint8_t dash(int i)
{
    return (i / 2) % 2 ? 0u : 255u;
}

void game_screen_preview(const uint8_t *pixels, int mirror, const hand_t *hand, float dead_zone)
{
    enum { N = GAME_PREVIEW };
    static uint8_t view[N * N];
    for (int y = 0; y < N; y++) {
        const uint8_t *src = &pixels[y * N];
        uint8_t *dst = &view[y * N];
        for (int x = 0; x < N; x++) {
            dst[x] = src[mirror ? N - 1 - x : x];
        }
    }

    /* Środkowy kwadrat i przekątne od jego rogów: dokładnie granice stref z hand_zone. */
    int lo = (int)((0.5f - dead_zone) * N + 0.5f);
    int hi = N - 1 - lo;
    for (int i = lo; i <= hi; i++) {
        view[lo * N + i] = dash(i);
        view[hi * N + i] = dash(i);
        view[i * N + lo] = dash(i);
        view[i * N + hi] = dash(i);
    }
    for (int i = 0; i < lo; i++) {
        view[i * N + i] = dash(i);
        view[i * N + (N - 1 - i)] = dash(i);
        view[(N - 1 - i) * N + i] = dash(i);
        view[(N - 1 - i) * N + (N - 1 - i)] = dash(i);
    }
    lcd_draw_gray(GAME_BOARD_W, GAME_TOP, view, N, N, 1);

    if (hand->found) {
        enum { DOT = 8 };
        int cx = (int)(hand->x * N) - DOT / 2;
        int cy = (int)(hand->y * N) - DOT / 2;
        cx = cx < 0 ? 0 : (cx > N - DOT ? N - DOT : cx);
        cy = cy < 0 ? 0 : (cy > N - DOT ? N - DOT : cy);
        lcd_fill_rect((uint16_t)(GAME_BOARD_W + cx), (uint16_t)(GAME_TOP + cy), DOT, DOT,
                      hand->fist ? COLOR_FOOD : COLOR_SNAKE);
    }
}

void game_screen_panel_off(void)
{
    lcd_fill_rect(GAME_BOARD_W, GAME_TOP, LCD_WIDTH - GAME_BOARD_W, LCD_HEIGHT - GAME_TOP, COLOR_BAR);
    lcd_draw_text(GAME_BOARD_W + 4, GAME_TOP + 10, "GESTY", COLOR_HINT, COLOR_BAR);
    lcd_draw_text(GAME_BOARD_W + 4, GAME_TOP + 30, "WYL", COLOR_TEXT, COLOR_BAR);
    lcd_draw_text_scaled(GAME_BOARD_W + 4, GAME_TOP + 70, "STRZALKI: RUCH", COLOR_TEXT, COLOR_BAR, 1);
    lcd_draw_text_scaled(GAME_BOARD_W + 4, GAME_TOP + 82, "A: START/PAUZA", COLOR_TEXT, COLOR_BAR, 1);
    lcd_draw_text_scaled(GAME_BOARD_W + 4, GAME_TOP + 94, "B: MENU", COLOR_TEXT, COLOR_BAR, 1);
}

void game_screen_gesture(const char *label, int percent)
{
    char line1[10];
    char line2[8];
    snprintf(line1, sizeof(line1), "%-7s", label);
    snprintf(line2, sizeof(line2), "%3d%%", percent);
    lcd_draw_text(GAME_BOARD_W + 4, GAME_TOP + GAME_PREVIEW + 10, line1, COLOR_HINT, COLOR_BAR);
    lcd_draw_text(GAME_BOARD_W + 4, GAME_TOP + GAME_PREVIEW + 30, line2, COLOR_TEXT, COLOR_BAR);
}
