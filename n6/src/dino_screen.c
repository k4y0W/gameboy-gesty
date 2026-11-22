/*
 * Dino: A/GORA lub pięść/dłoń w górnej strefie = skok, DOL lub dłoń w dolnej strefie = schylenie,
 * START = pauza, B = menu. Logika w core/src/dino.c, tu tylko rysowanie i sterowanie.
 *
 * Każdy obiekt rysujemy jednym oknem SPI obejmującym starą i nową pozycję:
 * tło i sprite składamy w buforze, więc nic nie miga i nie trzeba czyścić ekranu.
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "buzzer.h"
#include "dino.h"
#include "lcd.h"

#define BG GB_LIGHTEST
#define FG GB_DARKEST
#define BAR_H 16
#define TEXT_AREA_W 224 /* napisy po lewej, bo z prawej może być podgląd kamery */
#define MAX_STEPS_PER_UPDATE 4
#define JUMP_BUFFER_MS 200u /* skok zgłoszony między krokami gry (albo tuż przed lądowaniem) czeka tyle */

/* ------------------------------------------------------------- sprite'y */

typedef struct {
    int16_t w;
    int16_t h;
    const char *const *rows; /* '#' = piksel; krótszy wiersz = reszta pusta */
} sprite_t;

static const char *const DINO_BODY[] = {
    "           ########",
    "          ##########",
    "          ## #######",
    "          ##########",
    "          ##########",
    "          #####",
    "          ########",
    "#        #####",
    "#      #######",
    "##    ##########",
    "###  ######### #",
    "#############",
    "#############",
    " ###########",
    "  #########",
    "   #######",
    "    ######",
};
static const char *const DINO_LEGS[3][5] = {
    {"    ###  ##", "    ##    #", "    #     #", "    ##    ##", ""},
    {"    ###  ##", "    ##    ###", "    #", "    ##", ""},
    {"    ###  ##", "     ##   #", "          #", "          ##", ""},
};
static const char *const DINO_DUCK[2][12] = {
    {"                   #######", "#      ############ ######", "##   ################ ####",
     "###########################", " #########################", "  ####################",
     "   ################ #", "    ##########", "     ###  ##", "     ##    ##", "     #", "     ##"},
    {"                   #######", "#      ############ ######", "##   ################ ####",
     "###########################", " #########################", "  ####################",
     "   ################ #", "    ##########", "     ###  ##", "      ##   #", "           #",
     "           ##"},
};
static const char *const CACTUS_SMALL[] = {
    "   ##", "   ##", "   ## #", "#  ## ##", "## ## ##", "## ## ##", "## ####", "## ##",
    " ####", "   ##", "   ##", "   ##", "   ##", "   ##", "   ##", "   ##", "   ##", "   ##",
};
static const char *const CACTUS_BIG[] = {
    "    ####", "    ####", "    ####  #", "    ####  ##", "##  ####  ##", "##  ####  ##",
    "##  ####  ##", "##  ####  ##", "##  ####  ##", "##  #######", "### ######", " #######",
    "  ######", "    ####", "    ####", "    ####", "    ####", "    ####", "    ####",
    "    ####", "    ####", "    ####", "    ####", "    ####", "    ####", "    ####",
};
static const char *const BIRD[2][14] = {
    {"     #", "     ##", "     ###", "  #  ####", " ### #####", "###########",
     "##############", "    ###########", "     ##############", "      #########", "", "", "", ""},
    {"", "", "", "  #", " ###", "###########", "##############", "    ###########",
     "     ##############", "      #########", "      #####", "      ####", "      ###", "      ##"},
};

/* --------------------------------------------------------------- bufor */

static uint8_t buffer[64 * 48 * 2];

static void put_pixel(int bw, int x, int y, uint16_t color)
{
    uint8_t *p = &buffer[(y * bw + x) * 2];
    p[0] = (uint8_t)(color >> 8);
    p[1] = (uint8_t)color;
}

static void draw_rows(int bw, int bh, int ox, int oy, const char *const *rows, int h, int w)
{
    for (int r = 0; r < h; r++) {
        int y = oy + r;
        if (y < 0 || y >= bh) {
            continue;
        }
        const char *row = rows[r];
        for (int c = 0; c < w && row[c] != '\0'; c++) {
            int x = ox + c;
            if (row[c] == '#' && x >= 0 && x < bw) {
                put_pixel(bw, x, y, FG);
            }
        }
    }
}

static dino_rect_t rect_union(dino_rect_t a, dino_rect_t b)
{
    int x0 = a.x < b.x ? a.x : b.x;
    int y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    dino_rect_t r = {(int16_t)x0, (int16_t)y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
    return r;
}

typedef void (*painter_t)(int bw, int bh, int ox, int oy, const void *arg);

static bool clip(dino_rect_t r, int *x0, int *y0, int *bw, int *bh)
{
    int x1 = r.x + r.w > LCD_WIDTH ? LCD_WIDTH : r.x + r.w;
    int y1 = r.y + r.h > DINO_GROUND_Y ? DINO_GROUND_Y : r.y + r.h;
    *x0 = r.x < 0 ? 0 : r.x;
    *y0 = r.y < BAR_H ? BAR_H : r.y;
    *bw = x1 - *x0;
    *bh = y1 - *y0;
    return *bw > 0 && *bh > 0;
}

/* Rysuje obszar old ∪ new: tło, a na nim obiekt w nowym miejscu (gdy visible). */
static void blit(dino_rect_t old, dino_rect_t now, bool visible, painter_t paint, const void *arg)
{
    int x0, y0, bw, bh;
    if (!clip(rect_union(old, now), &x0, &y0, &bw, &bh)) {
        return;
    }
    if (bw * bh * 2 > (int)sizeof(buffer)) {
        /* Pozycje daleko od siebie (np. nowa gra): osobno zmaż starą i narysuj nową. */
        if (clip(old, &x0, &y0, &bw, &bh)) {
            lcd_fill_rect((uint16_t)x0, (uint16_t)y0, (uint16_t)bw, (uint16_t)bh, BG);
        }
        if (visible) {
            blit(now, now, true, paint, arg);
        }
        return;
    }
    for (int i = 0; i < bw * bh; i++) {
        buffer[i * 2] = (uint8_t)(BG >> 8);
        buffer[i * 2 + 1] = (uint8_t)BG;
    }
    if (visible) {
        paint(bw, bh, now.x - x0, now.y - y0, arg);
    }
    lcd_draw_raw((uint16_t)x0, (uint16_t)y0, (uint16_t)bw, (uint16_t)bh, buffer);
}

/* -------------------------------------------------------------- obiekty */

static dino_t game;
static dino_rect_t shown_player;
static dino_rect_t shown_obstacle[DINO_MAX_OBSTACLES];
static bool shown_active[DINO_MAX_OBSTACLES];
static uint32_t last_step;
static uint32_t shown_score = 0xFFFFFFFFu;
static uint32_t shown_high = 0xFFFFFFFFu;
static bool paused;
static uint32_t anim;
static bool jump_pending;
static uint32_t jump_time;

static void paint_player(int bw, int bh, int ox, int oy, const void *arg)
{
    (void)arg;
    if (game.ducking && game.height_fp == 0) {
        draw_rows(bw, bh, ox, oy, DINO_DUCK[(anim / 4) % 2], DINO_DUCK_H, DINO_DUCK_W + 2);
        return;
    }
    draw_rows(bw, bh, ox, oy, DINO_BODY, 17, DINO_W);
    int legs = (game.state != DINO_RUNNING || game.height_fp > 0) ? 0 : 1 + (int)((anim / 4) % 2);
    draw_rows(bw, bh, ox, oy + 17, DINO_LEGS[legs], 5, DINO_W);
}

static void paint_obstacle(int bw, int bh, int ox, int oy, const void *arg)
{
    const dino_obstacle_t *o = arg;
    switch (o->kind) {
    case DINO_CACTUS_SMALL:
        draw_rows(bw, bh, ox, oy, CACTUS_SMALL, 18, 8);
        break;
    case DINO_CACTUS_BIG:
        draw_rows(bw, bh, ox, oy, CACTUS_BIG, 26, 12);
        break;
    case DINO_CACTUS_GROUP:
        draw_rows(bw, bh, ox, oy, CACTUS_SMALL, 18, 8);
        draw_rows(bw, bh, ox + 7, oy, CACTUS_SMALL, 18, 8);
        draw_rows(bw, bh, ox + 14, oy, CACTUS_SMALL, 18, 8);
        break;
    default:
        draw_rows(bw, bh, ox, oy, BIRD[(anim / 6) % 2], 14, 20);
        break;
    }
}

static void draw_objects(void)
{
    dino_rect_t player = dino_player_rect(&game);
    blit(shown_player, player, true, paint_player, NULL);
    shown_player = player;
    for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
        const dino_obstacle_t *o = &game.obstacles[i];
        if (o->active) {
            dino_rect_t r = dino_obstacle_rect(o);
            blit(shown_active[i] ? shown_obstacle[i] : r, r, true, paint_obstacle, o);
            shown_obstacle[i] = r;
            shown_active[i] = true;
        } else if (shown_active[i]) {
            blit(shown_obstacle[i], shown_obstacle[i], false, paint_obstacle, o);
            shown_active[i] = false;
        }
    }
}

/* ---------------------------------------------------------------- napisy */

static void draw_score(void)
{
    if (game.score == shown_score && game.high_score == shown_high) {
        return;
    }
    char text[32];
    snprintf(text, sizeof(text), "WYNIK %05lu  REKORD %05lu", (unsigned long)game.score,
             (unsigned long)game.high_score);
    lcd_draw_text(4, 1, text, GB_LIGHTEST, GB_DARK);
    shown_score = game.score;
    shown_high = game.high_score;
}

static void message(const char *line1, const char *line2)
{
    lcd_fill_rect(0, 60, TEXT_AREA_W, 52, BG);
    if (line1 == NULL) {
        return;
    }
    int w1 = (int)strlen(line1) * 12;
    int w2 = (int)strlen(line2) * 12;
    lcd_draw_text((uint16_t)((TEXT_AREA_W - w1) / 2), 66, line1, FG, BG);
    lcd_draw_text((uint16_t)((TEXT_AREA_W - w2) / 2), 90, line2, GB_DARK, BG);
}

static void draw_ground(void)
{
    lcd_fill_rect(0, DINO_GROUND_Y, LCD_WIDTH, 2, FG);
    lcd_fill_rect(0, DINO_GROUND_Y + 2, LCD_WIDTH, LCD_HEIGHT - DINO_GROUND_Y - 2, BG);
    /* Kilka kamyków pod linią, stałych, żeby nie przerysowywać ziemi. */
    for (int x = 7; x < LCD_WIDTH; x += 23) {
        lcd_fill_rect((uint16_t)x, (uint16_t)(DINO_GROUND_Y + 5 + (x * 7) % 9), (uint16_t)(2 + x % 3), 1, GB_DARK);
    }
}

void dino_screen_enter(uint32_t now)
{
    bool returning = record_ctx.returning;
    record_ctx.returning = false;
    if (!returning) {
        dino_init(&game, now * 2246822519u + 7u, true);
    }
    paused = false;
    jump_pending = false;
    lcd_fill_rect(0, 0, LCD_WIDTH, BAR_H, GB_DARK);
    lcd_fill_rect(0, BAR_H, LCD_WIDTH, DINO_GROUND_Y - BAR_H, BG);
    draw_ground();
    shown_score = shown_high = 0xFFFFFFFFu;
    draw_score();
    shown_player = dino_player_rect(&game);
    memset(shown_active, 0, sizeof(shown_active));
    draw_objects();
    if (returning) {
        message(record_ctx.is_record ? "REKORD SESJI!" : "KONIEC", "A: ZNOWU B: MENU");
    } else {
        message("DINO", "A/PIESC: SKOK");
    }
    last_step = now;
}

screen_id_t dino_screen_update(uint32_t now, const controls_t *c)
{
    uint8_t p = c->buttons.pressed;
    if (p & BTN_B) {
        buzzer_play(SOUND_BACK);
        return SCREEN_MENU;
    }
    if ((p & BTN_START) && game.state == DINO_RUNNING) {
        paused = !paused;
        message(paused ? "PAUZA" : NULL, "START: DALEJ");
        last_step = now;
    }
    if (paused) {
        return SCREEN_DINO;
    }

    /*
     * Gest albo klawisz przychodzi w dowolnym obiegu pętli, a krok gry jest co 33 ms,
     * więc skok czeka na najbliższy krok, w którym dinozaur stoi na ziemi.
     */
    bool want_jump = (p & (BTN_A | BTN_UP)) != 0;
    if (c->has_gesture && (c->gesture == GESTURE_UP || c->gesture == GESTURE_FIST)) {
        want_jump = true;
    }
    if (game.state != DINO_RUNNING && (p & BTN_START)) {
        want_jump = true;
    }
    if (want_jump) {
        jump_pending = true;
        jump_time = now;
    }
    if (jump_pending && now - jump_time > JUMP_BUFFER_MS) {
        jump_pending = false;
    }
    bool duck = (c->buttons.held & BTN_DOWN) != 0 || (c->hand_found && c->zone == GESTURE_DOWN);

    int steps = 0;
    while (now - last_step >= DINO_STEP_MS && steps < MAX_STEPS_PER_UPDATE) {
        dino_state_t before = game.state;
        bool on_ground = game.height_fp == 0;
        bool jump = jump_pending && (on_ground || game.state != DINO_RUNNING);
        dino_events_t ev = dino_step(&game, jump, duck);
        if (jump && (ev.jumped || game.state != before)) {
            jump_pending = false; /* skok wykorzystany */
        }
        last_step += DINO_STEP_MS;
        steps++;
        anim++;
        if (before != DINO_RUNNING && game.state == DINO_RUNNING) {
            message(NULL, "");
            buzzer_play(SOUND_START);
        }
        if (ev.jumped) {
            buzzer_play(SOUND_JUMP);
        }
        if (ev.milestone) {
            buzzer_play(SOUND_POINT);
        }
        if (ev.crashed) {
            buzzer_play(SOUND_OVER);
            draw_objects();
            draw_score();
            int place = scoreboard_add(&scores, GAME_DINO, game.score);
            if (place > 0 && game.score > 0) {
                record_ctx = (record_ctx_t){GAME_DINO, place, SCREEN_DINO, place == 1, false};
                return place == 1 ? SCREEN_PHOTO : SCREEN_NAME;
            }
            message("KONIEC", "A: ZNOWU B: MENU");
        }
    }
    if (now - last_step > DINO_STEP_MS * MAX_STEPS_PER_UPDATE) {
        last_step = now; /* długa przerwa (np. sieć): nie nadrabiamy, tylko jedziemy dalej */
    }
    if (steps > 0) {
        draw_objects();
        draw_score();
    }
    return SCREEN_DINO;
}
