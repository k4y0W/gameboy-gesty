/* Snake: strzałki lub strefa dłoni skręcają, A/START lub pięść startuje i pauzuje, B wraca do menu. */
#include "app.h"
#include "buzzer.h"
#include "game_screen.h"
#include "snake.h"
#include "stm32n6xx_hal.h"

#define SNAKE_TICK_MS 500u

static snake_t game;
static uint32_t last_tick;
static snake_state_t shown_state;

static void redraw(void)
{
    game_screen_full(&game);
    game_screen_status(&game);
    if (!settings.gestures) {
        game_screen_panel_off();
    }
}

void snake_screen_enter(uint32_t now)
{
    if (record_ctx.returning) {
        record_ctx.returning = false;
        last_tick = now;
        shown_state = game.state;
        redraw();
        if (record_ctx.is_record) {
            game_screen_record();
        }
        return;
    }
    snake_init(&game, now * 2654435761u + 1u, true);
    last_tick = now;
    shown_state = game.state;
    redraw();
}

static gesture_t button_gesture(uint8_t pressed)
{
    if (pressed & BTN_UP) {
        return GESTURE_UP;
    }
    if (pressed & BTN_DOWN) {
        return GESTURE_DOWN;
    }
    if (pressed & BTN_LEFT) {
        return GESTURE_LEFT;
    }
    if (pressed & BTN_RIGHT) {
        return GESTURE_RIGHT;
    }
    if (pressed & (BTN_A | BTN_START)) {
        return GESTURE_FIST;
    }
    return GESTURE_NONE;
}

screen_id_t snake_screen_update(uint32_t now, const controls_t *c)
{
    if (c->buttons.pressed & BTN_B) {
        buzzer_play(SOUND_BACK);
        return SCREEN_MENU;
    }
    gesture_t g = button_gesture(c->buttons.pressed);
    if (g == GESTURE_NONE && c->has_gesture) {
        g = c->gesture;
    }
    if (g != GESTURE_NONE) {
        snake_state_t before = game.state;
        snake_handle_gesture(&game, g);
        if (before != SNAKE_RUNNING && game.state == SNAKE_RUNNING) {
            buzzer_play(SOUND_START);
            last_tick = now;
        }
    }

    if (now - last_tick >= SNAKE_TICK_MS) {
        last_tick = now;
        snake_changes_t changes = snake_step(&game);
        game_screen_changes(&game, &changes);
        if (changes.ate) {
            game_screen_status(&game);
            buzzer_play(SOUND_EAT);
        }
    }
    if (game.state != shown_state) {
        int place = 0;
        if (game.state == SNAKE_GAME_OVER || game.state == SNAKE_WON) {
            buzzer_play(game.state == SNAKE_WON ? SOUND_START : SOUND_OVER);
            place = scoreboard_add(&scores, GAME_SNAKE, game.score);
        }
        shown_state = game.state;
        if (place > 0 && game.score > 0) {
            record_ctx = (record_ctx_t){GAME_SNAKE, place, SCREEN_SNAKE, place == 1, false};
            return place == 1 ? SCREEN_PHOTO : SCREEN_NAME;
        }
        redraw();
    }
    return SCREEN_SNAKE;
}
