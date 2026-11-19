#include "snake.h"

#include <string.h>

#define START_LENGTH 3

static uint32_t next_random(snake_t *g)
{
    /* xorshift32: stan nie może być zerem */
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

/* Losuje jedno z wolnych pól równomiernie. Zwraca false, gdy plansza jest pełna. */
static bool place_food(snake_t *g)
{
    int free_cells = SNAKE_MAX_CELLS - g->length;
    if (free_cells <= 0) {
        return false;
    }
    int skip = (int)(next_random(g) % (uint32_t)free_cells);
    for (int y = 0; y < SNAKE_HEIGHT; y++) {
        for (int x = 0; x < SNAKE_WIDTH; x++) {
            if (g->occupied[y][x]) {
                continue;
            }
            if (skip-- == 0) {
                g->food.x = (int8_t)x;
                g->food.y = (int8_t)y;
                return true;
            }
        }
    }
    return false;
}

static void reset_round(snake_t *g)
{
    memset(g->occupied, 0, sizeof(g->occupied));
    g->length = START_LENGTH;
    g->head = START_LENGTH - 1;
    g->dir_x = 1;
    g->dir_y = 0;
    g->next_x = 1;
    g->next_y = 0;
    g->score = 0;

    int8_t start_x = SNAKE_WIDTH / 2 - START_LENGTH;
    int8_t start_y = SNAKE_HEIGHT / 2;
    for (int i = 0; i < START_LENGTH; i++) {
        g->body[i].x = (int8_t)(start_x + i);
        g->body[i].y = start_y;
        g->occupied[start_y][start_x + i] = 1;
    }
    place_food(g);
}

void snake_init(snake_t *g, uint32_t seed, bool wrap_walls)
{
    memset(g, 0, sizeof(*g));
    g->seed = seed == 0 ? 0x1234567u : seed;
    g->rng = g->seed;
    g->wrap_walls = wrap_walls;
    g->state = SNAKE_READY;
    reset_round(g);
}

static void steer(snake_t *g, int8_t dx, int8_t dy)
{
    /* Zawrócenie w miejscu zabiłoby węża, więc porównujemy z wykonanym ruchem. */
    if (g->dir_x == -dx && g->dir_y == -dy) {
        return;
    }
    g->next_x = dx;
    g->next_y = dy;
}

void snake_handle_gesture(snake_t *g, gesture_t gesture)
{
    if (gesture == GESTURE_FIST) {
        switch (g->state) {
        case SNAKE_READY:
        case SNAKE_PAUSED:
            g->state = SNAKE_RUNNING;
            break;
        case SNAKE_RUNNING:
            g->state = SNAKE_PAUSED;
            break;
        case SNAKE_GAME_OVER:
        case SNAKE_WON:
            reset_round(g);
            g->state = SNAKE_READY;
            break;
        }
        return;
    }

    if (g->state != SNAKE_RUNNING) {
        return;
    }
    switch (gesture) {
    case GESTURE_UP:
        steer(g, 0, -1);
        break;
    case GESTURE_DOWN:
        steer(g, 0, 1);
        break;
    case GESTURE_LEFT:
        steer(g, -1, 0);
        break;
    case GESTURE_RIGHT:
        steer(g, 1, 0);
        break;
    default:
        break;
    }
}

snake_changes_t snake_step(snake_t *g)
{
    snake_changes_t changes;
    memset(&changes, 0, sizeof(changes));
    if (g->state != SNAKE_RUNNING) {
        return changes;
    }

    g->dir_x = g->next_x;
    g->dir_y = g->next_y;

    snake_cell_t current = g->body[g->head];
    int x = current.x + g->dir_x;
    int y = current.y + g->dir_y;

    if (g->wrap_walls) {
        x = (x + SNAKE_WIDTH) % SNAKE_WIDTH;
        y = (y + SNAKE_HEIGHT) % SNAKE_HEIGHT;
    } else if (x < 0 || x >= SNAKE_WIDTH || y < 0 || y >= SNAKE_HEIGHT) {
        g->state = SNAKE_GAME_OVER;
        return changes;
    }

    bool eats = (x == g->food.x && y == g->food.y);
    uint16_t tail_index = (uint16_t)((g->head + SNAKE_MAX_CELLS + 1u - g->length) % SNAKE_MAX_CELLS);
    snake_cell_t tail = g->body[tail_index];

    /* Ogon zwalnia pole w tym samym kroku, więc można wejść na jego miejsce. */
    if (!eats) {
        g->occupied[tail.y][tail.x] = 0;
    }
    if (g->occupied[y][x]) {
        if (!eats) {
            g->occupied[tail.y][tail.x] = 1;
        }
        g->state = SNAKE_GAME_OVER;
        return changes;
    }

    g->head = (uint16_t)((g->head + 1u) % SNAKE_MAX_CELLS);
    g->body[g->head].x = (int8_t)x;
    g->body[g->head].y = (int8_t)y;
    g->occupied[y][x] = 1;

    changes.moved = true;
    changes.head = g->body[g->head];

    if (eats) {
        g->length++;
        g->score++;
        changes.ate = true;
        if (place_food(g)) {
            changes.has_food = true;
            changes.food = g->food;
        } else {
            g->state = SNAKE_WON;
        }
    } else if (tail.x != x || tail.y != y) {
        /* Gdy głowa weszła na pole ogona, tego pola nie wolno wyczyścić. */
        changes.has_cleared = true;
        changes.cleared = tail;
    }
    return changes;
}
