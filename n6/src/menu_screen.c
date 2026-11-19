/* Menu startowe i ustawienia. Tylko przyciski (lub klawiatura Maca), bez gestów. */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "buzzer.h"
#include "lcd.h"

settings_t settings = {true, 3, false, true};
scoreboard_t scores;

enum { ITEM_H = 26, CHAR_W = 12 };

/* Wiersz menu: wybrany jest odwrócony (ciemne tło, jasny tekst), szerokość stała, więc nic nie zostaje po starym. */
static void draw_item(int x, int y, int width_chars, const char *text, bool selected)
{
    char line[32];
    snprintf(line, sizeof(line), "%-*s", width_chars, text);
    uint16_t fg = selected ? GB_LIGHTEST : GB_DARKEST;
    uint16_t bg = selected ? GB_DARKEST : GB_LIGHTEST;
    lcd_fill_rect((uint16_t)(x - 6), (uint16_t)(y - 5), (uint16_t)(width_chars * CHAR_W + 12), ITEM_H - 2, bg);
    lcd_draw_text((uint16_t)x, (uint16_t)y, line, fg, bg);
}

static void draw_centered(int y, const char *text, uint8_t scale, uint16_t fg, uint16_t bg)
{
    int width = (int)strlen(text) * 6 * scale;
    lcd_draw_text_scaled((uint16_t)((LCD_WIDTH - width) / 2), (uint16_t)y, text, fg, bg, scale);
}

/* ---------------------------------------------------------------- menu */

static const char *const MENU_ITEMS[] = {"SNAKE", "DINO", "WYNIKI", "USTAWIENIA"};
#define MENU_COUNT 4
#define MENU_X 100
#define MENU_Y 88
#define MENU_W 10
static int menu_cursor;
int menu_debug_cursor;

void menu_enter(void)
{
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, GB_LIGHTEST);
    lcd_fill_rect(0, 0, LCD_WIDTH, 6, GB_DARK);
    draw_centered(28, "GAMEBOY", 4, GB_DARKEST, GB_LIGHTEST);
    for (int i = 0; i < MENU_COUNT; i++) {
        draw_item(MENU_X, MENU_Y + i * ITEM_H, MENU_W, MENU_ITEMS[i], i == menu_cursor);
    }
    draw_centered(204, "A: WYBOR  GORA/DOL: RUCH", 1, GB_DARK, GB_LIGHTEST);
    draw_centered(218, settings.gestures ? "GESTY W GRACH: TAK" : "GESTY W GRACH: NIE", 1, GB_DARK, GB_LIGHTEST);
}

screen_id_t menu_update(uint32_t now, const controls_t *c)
{
    (void)now;
    uint8_t p = c->buttons.pressed;
    int old = menu_cursor;
    if (p & BTN_UP) {
        menu_cursor = (menu_cursor + MENU_COUNT - 1) % MENU_COUNT;
    }
    if (p & BTN_DOWN) {
        menu_cursor = (menu_cursor + 1) % MENU_COUNT;
    }
    if (menu_cursor != old) {
        menu_debug_cursor = menu_cursor;
        draw_item(MENU_X, MENU_Y + old * ITEM_H, MENU_W, MENU_ITEMS[old], false);
        draw_item(MENU_X, MENU_Y + menu_cursor * ITEM_H, MENU_W, MENU_ITEMS[menu_cursor], true);
        buzzer_play(SOUND_MOVE);
    }
    if (p & (BTN_A | BTN_START)) {
        buzzer_play(SOUND_SELECT);
        static const screen_id_t targets[MENU_COUNT] = {SCREEN_SNAKE, SCREEN_DINO, SCREEN_SCORES, SCREEN_SETTINGS};
        return targets[menu_cursor];
    }
    return SCREEN_MENU;
}

/* ----------------------------------------------------------- ustawienia */

enum { SET_GESTURES = 0, SET_VOLUME, SET_MIRROR, SET_ROTATE, SET_BACK, SET_COUNT };
#define SET_X 40
#define SET_Y 70
#define SET_W 19
static int set_cursor;

static void setting_text(int item, char *out, size_t size)
{
    switch (item) {
    case SET_GESTURES:
        snprintf(out, size, "GESTY W GRZE   %s", settings.gestures ? "TAK" : "NIE");
        break;
    case SET_VOLUME:
        snprintf(out, size, "GLOSNOSC       %d/%d", settings.volume, BUZZER_MAX_VOLUME);
        break;
    case SET_MIRROR:
        snprintf(out, size, "LUSTRO KAMERY  %s", settings.mirror ? "TAK" : "NIE");
        break;
    case SET_ROTATE:
        snprintf(out, size, "OBROT KAMERY   %s", settings.rotate ? "TAK" : "NIE");
        break;
    default:
        snprintf(out, size, "POWROT");
        break;
    }
}

static void draw_setting(int item)
{
    char text[32];
    setting_text(item, text, sizeof(text));
    draw_item(SET_X, SET_Y + item * ITEM_H, SET_W, text, item == set_cursor);
}

void settings_enter(void)
{
    set_cursor = 0;
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, GB_LIGHTEST);
    lcd_fill_rect(0, 0, LCD_WIDTH, 6, GB_DARK);
    draw_centered(24, "USTAWIENIA", 3, GB_DARKEST, GB_LIGHTEST);
    for (int i = 0; i < SET_COUNT; i++) {
        draw_setting(i);
    }
    draw_centered(212, "LEWO/PRAWO/A: ZMIANA  B: WROC", 1, GB_DARK, GB_LIGHTEST);
}

screen_id_t settings_update(uint32_t now, const controls_t *c)
{
    (void)now;
    uint8_t p = c->buttons.pressed;
    int old = set_cursor;
    if (p & BTN_UP) {
        set_cursor = (set_cursor + SET_COUNT - 1) % SET_COUNT;
    }
    if (p & BTN_DOWN) {
        set_cursor = (set_cursor + 1) % SET_COUNT;
    }
    if (set_cursor != old) {
        draw_setting(old);
        draw_setting(set_cursor);
        buzzer_play(SOUND_MOVE);
    }

    if (p & BTN_B) {
        buzzer_play(SOUND_BACK);
        return SCREEN_MENU;
    }
    int step = (p & BTN_LEFT) ? -1 : ((p & (BTN_RIGHT | BTN_A | BTN_START)) ? 1 : 0);
    if (step == 0) {
        return SCREEN_SETTINGS;
    }
    switch (set_cursor) {
    case SET_GESTURES:
        settings.gestures = !settings.gestures;
        break;
    case SET_VOLUME:
        settings.volume += step;
        if (settings.volume > BUZZER_MAX_VOLUME) {
            settings.volume = 0; /* A i PRAWO przechodzą w kółko */
        }
        if (settings.volume < 0) {
            settings.volume = 0;
        }
        buzzer_set_volume(settings.volume);
        break;
    case SET_MIRROR:
        settings.mirror = !settings.mirror;
        break;
    case SET_ROTATE:
        settings.rotate = !settings.rotate;
        break;
    default:
        if (p & (BTN_A | BTN_START)) {
            buzzer_play(SOUND_BACK);
            return SCREEN_MENU;
        }
        return SCREEN_SETTINGS;
    }
    draw_setting(set_cursor);
    buzzer_play(SOUND_MOVE); /* słychać od razu nową głośność */
    return SCREEN_SETTINGS;
}

/* --------------------------------------------------------------- wyniki */

static void draw_column(int x, const char *title, int game)
{
    lcd_draw_text((uint16_t)x, 62, title, GB_DARK, GB_LIGHTEST);
    for (int i = 0; i < SCOREBOARD_SIZE; i++) {
        char line[24];
        if (i < scores.count[game]) {
            const score_entry_t *e = &scores.top[game][i];
            snprintf(line, sizeof(line), "%d. %5lu", i + 1, (unsigned long)e->score);
        } else {
            snprintf(line, sizeof(line), "%d.     -", i + 1);
        }
        uint16_t fg = i == 0 && scores.count[game] ? GB_DARKEST : GB_DARK;
        lcd_draw_text((uint16_t)x, (uint16_t)(88 + i * 22), line, fg, GB_LIGHTEST);
    }
    char rounds[24];
    snprintf(rounds, sizeof(rounds), "GIER: %u", (unsigned)scores.rounds[game]);
    lcd_draw_text_scaled((uint16_t)x, 202, rounds, GB_DARK, GB_LIGHTEST, 1);
}

void scores_enter(void)
{
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, GB_LIGHTEST);
    lcd_fill_rect(0, 0, LCD_WIDTH, 6, GB_DARK);
    draw_centered(20, "WYNIKI SESJI", 3, GB_DARKEST, GB_LIGHTEST);
    draw_column(28, "SNAKE", GAME_SNAKE);
    draw_column(180, "DINO", GAME_DINO);
    lcd_fill_rect(LCD_WIDTH / 2 - 1, 60, 2, 140, GB_LIGHT);
    draw_centered(222, "B LUB A: MENU", 1, GB_DARK, GB_LIGHTEST);
}

screen_id_t scores_update(uint32_t now, const controls_t *c)
{
    (void)now;
    if (c->buttons.pressed & (BTN_A | BTN_B | BTN_START)) {
        buzzer_play(SOUND_BACK);
        return SCREEN_MENU;
    }
    return SCREEN_SCORES;
}
