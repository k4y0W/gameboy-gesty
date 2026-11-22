/*
 * Ekran zdjęcia rekordzisty: podgląd na żywo z kamery, odliczanie 3-2-1,
 * zapis klatki 96x96 (przeskalowanej do 48x48 w scoreboard_t), krótki dźwięk migawki,
 * podgląd zrobionego zdjęcia przez ~2 s i przejście do wpisywania nicku.
 * Przycisk B pomija zdjęcie i od razu przechodzi do wpisywania nicku.
 */
#include <string.h>

#include "app.h"
#include "buzzer.h"
#include "camera.h"
#include "lcd.h"

#define PREVIEW_SIZE CAMERA_SIZE
#define PREVIEW_X ((LCD_WIDTH - PREVIEW_SIZE) / 2)
#define PREVIEW_Y 44
#define COUNTDOWN_MS 3000u
#define REVIEW_MS 2000u

typedef enum {
    PHOTO_COUNTDOWN = 0,
    PHOTO_REVIEW,
} photo_phase_t;

static photo_phase_t phase;
static uint32_t phase_start;
static int shown_digit;
static bool has_frame;
static uint8_t latest_frame[PREVIEW_SIZE * PREVIEW_SIZE];

static void draw_centered(int y, const char *text, uint8_t scale, uint16_t fg, uint16_t bg)
{
    int width = (int)strlen(text) * 6 * scale;
    lcd_draw_text_scaled((uint16_t)((LCD_WIDTH - width) / 2), (uint16_t)y, text, fg, bg, scale);
}

static void draw_frame_border(uint16_t color)
{
    lcd_fill_rect(PREVIEW_X - 2, PREVIEW_Y - 2, PREVIEW_SIZE + 4, 2, color);
    lcd_fill_rect(PREVIEW_X - 2, PREVIEW_Y + PREVIEW_SIZE, PREVIEW_SIZE + 4, 2, color);
    lcd_fill_rect(PREVIEW_X - 2, PREVIEW_Y, 2, PREVIEW_SIZE, color);
    lcd_fill_rect(PREVIEW_X + PREVIEW_SIZE, PREVIEW_Y, 2, PREVIEW_SIZE, color);
}

static void draw_status_area(const char *text, uint8_t scale, uint16_t fg)
{
    lcd_fill_rect(40, 150, LCD_WIDTH - 80, 44, GB_LIGHTEST);
    draw_centered(156, text, scale, fg, GB_LIGHTEST);
}

void photo_screen_enter(uint32_t now)
{
    phase = PHOTO_COUNTDOWN;
    phase_start = now;
    shown_digit = 0;
    has_frame = false;

    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, GB_LIGHTEST);
    lcd_fill_rect(0, 0, LCD_WIDTH, 6, GB_DARK);
    draw_centered(14, "REKORD! USMIECH", 2, GB_DARKEST, GB_LIGHTEST);

    draw_frame_border(GB_DARKEST);
    lcd_fill_rect(PREVIEW_X, PREVIEW_Y, PREVIEW_SIZE, PREVIEW_SIZE, GB_DARK);
    draw_centered(PREVIEW_Y + 42, "KAMERA...", 1, GB_LIGHTEST, GB_DARK);

    draw_centered(216, "B: POMIN ZDJECIE", 1, GB_DARK, GB_LIGHTEST);
}

void photo_screen_frame(const uint8_t *pixels)
{
    if (phase != PHOTO_COUNTDOWN) {
        return;
    }
    /* Obrót 180° został już wykonany w main.c; tu dokładamy lustro, jak na podglądzie gry. */
    for (int y = 0; y < PREVIEW_SIZE; y++) {
        const uint8_t *src = &pixels[y * PREVIEW_SIZE];
        uint8_t *dst = &latest_frame[y * PREVIEW_SIZE];
        if (settings.mirror) {
            for (int x = 0; x < PREVIEW_SIZE; x++) {
                dst[x] = src[PREVIEW_SIZE - 1 - x];
            }
        } else {
            memcpy(dst, src, PREVIEW_SIZE);
        }
    }
    has_frame = true;
    lcd_draw_gray(PREVIEW_X, PREVIEW_Y, latest_frame, PREVIEW_SIZE, PREVIEW_SIZE, 1);
}

screen_id_t photo_screen_update(uint32_t now, const controls_t *c)
{
    uint8_t p = c->buttons.pressed;

    if (phase == PHOTO_COUNTDOWN) {
        if (p & BTN_B) {
            buzzer_play(SOUND_BACK);
            scoreboard_clear_photo(&scores, record_ctx.game);
            return SCREEN_NAME;
        }
        uint32_t elapsed = now - phase_start;
        if (elapsed >= COUNTDOWN_MS) {
            phase = PHOTO_REVIEW;
            phase_start = now;
            if (has_frame) {
                scoreboard_set_photo(&scores, record_ctx.game, latest_frame);
                buzzer_play(SOUND_SHUTTER);
                draw_frame_border(GB_DARK);
                lcd_draw_gray(PREVIEW_X, PREVIEW_Y, latest_frame, PREVIEW_SIZE, PREVIEW_SIZE, 1);
                draw_status_area("ZDJECIE GOTOWE!", 2, GB_DARKEST);
            } else {
                scoreboard_clear_photo(&scores, record_ctx.game);
                buzzer_play(SOUND_BACK);
                draw_status_area("BRAK SYGNALU KAMERY", 1, GB_DARK);
            }
            lcd_fill_rect(0, 212, LCD_WIDTH, 16, GB_LIGHTEST);
            draw_centered(216, "A/START: WPISZ NICK", 1, GB_DARK, GB_LIGHTEST);
            return SCREEN_PHOTO;
        }
        int digit = 3 - (int)(elapsed / 1000u);
        if (digit != shown_digit) {
            shown_digit = digit;
            char text[2] = {(char)('0' + digit), '\0'};
            draw_status_area(text, 4, GB_DARKEST);
            buzzer_play(SOUND_MOVE);
        }
        return SCREEN_PHOTO;
    }

    if (now - phase_start >= REVIEW_MS || (p & (BTN_A | BTN_START))) {
        return SCREEN_NAME;
    }
    return SCREEN_PHOTO;
}
