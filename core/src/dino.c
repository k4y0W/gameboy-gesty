#include "dino.h"

#include <string.h>

#define FP 256
#define JUMP_VELOCITY (FP * 19 / 2) /* 9.5 px na krok: skok na ok. 75 px, ok. 1 s w powietrzu */
#define GRAVITY (FP * 6 / 10)
#define FAST_FALL (GRAVITY * 3)
#define START_SPEED (FP * 4)
#define MAX_SPEED (FP * 10)
#define RESTART_DELAY 15 /* kroków po kolizji, zanim skok zacznie nową grę */
#define HITBOX_INSET 3   /* mniejsze prostokąty kolizji, żeby otarcie o róg nie kończyło gry */

static uint32_t next_random(dino_t *g)
{
    /* xorshift32: mały i wystarczający do losowania przeszkód */
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return x;
}

static int32_t random_range(dino_t *g, int32_t lo, int32_t hi)
{
    return lo + (int32_t)(next_random(g) % (uint32_t)(hi - lo + 1));
}

void dino_init(dino_t *g, uint32_t seed, bool keep_high_score)
{
    uint32_t high = keep_high_score ? g->high_score : 0;
    memset(g, 0, sizeof(*g));
    g->high_score = high;
    g->state = DINO_READY;
    g->speed_fp = START_SPEED;
    g->rng = seed ? seed : 0x9E3779B9u;
    g->next_spawn_fp = FP * 120;
}

dino_rect_t dino_player_rect(const dino_t *g)
{
    int16_t lift = (int16_t)(g->height_fp / FP);
    dino_rect_t r;
    r.x = DINO_X;
    if (g->ducking && g->height_fp == 0) {
        r.w = DINO_DUCK_W;
        r.h = DINO_DUCK_H;
    } else {
        r.w = DINO_W;
        r.h = DINO_H;
    }
    r.y = (int16_t)(DINO_GROUND_Y - r.h - lift);
    return r;
}

dino_rect_t dino_obstacle_rect(const dino_obstacle_t *o)
{
    dino_rect_t r = {(int16_t)(o->x_fp / FP), o->y, o->w, o->h};
    return r;
}

static void spawn(dino_t *g)
{
    dino_obstacle_t *slot = NULL;
    for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
        if (!g->obstacles[i].active) {
            slot = &g->obstacles[i];
            break;
        }
    }
    if (slot == NULL) {
        return;
    }

    int kinds = g->score >= DINO_BIRD_SCORE ? 4 : 3;
    slot->active = true;
    slot->kind = (uint8_t)random_range(g, 0, kinds - 1);
    slot->x_fp = FP * DINO_SCREEN_W;
    switch (slot->kind) {
    case DINO_CACTUS_SMALL:
        slot->w = 8;
        slot->h = 18;
        slot->y = (int16_t)(DINO_GROUND_Y - slot->h);
        break;
    case DINO_CACTUS_BIG:
        slot->w = 12;
        slot->h = 26;
        slot->y = (int16_t)(DINO_GROUND_Y - slot->h);
        break;
    case DINO_CACTUS_GROUP:
        slot->w = 22;
        slot->h = 18;
        slot->y = (int16_t)(DINO_GROUND_Y - slot->h);
        break;
    default: {
        /* Trzy wysokości: nisko (skacz), średnio (schyl się), wysoko (przechodzi nad głową). */
        static const int16_t bottoms[3] = {0, 14, 30};
        slot->w = 20;
        slot->h = 14;
        slot->y = (int16_t)(DINO_GROUND_Y - bottoms[random_range(g, 0, 2)] - slot->h);
        break;
    }
    }

    /* Odstęp pozwala wylądować po poprzednim skoku i odbić się znowu. */
    int32_t air_steps = 2 * JUMP_VELOCITY / GRAVITY;
    int32_t min_gap = g->speed_fp * (air_steps + 6) + FP * slot->w;
    g->next_spawn_fp = min_gap + random_range(g, 0, FP * 160);
}

static bool overlaps(dino_rect_t a, dino_rect_t b)
{
    return a.x + HITBOX_INSET < b.x + b.w - HITBOX_INSET && b.x + HITBOX_INSET < a.x + a.w - HITBOX_INSET &&
           a.y + HITBOX_INSET < b.y + b.h - HITBOX_INSET && b.y + HITBOX_INSET < a.y + a.h - HITBOX_INSET;
}

dino_events_t dino_step(dino_t *g, bool jump, bool duck)
{
    dino_events_t ev = {false, false, false};

    if (g->state == DINO_OVER) {
        g->over_steps++;
        if (jump && g->over_steps >= RESTART_DELAY) {
            dino_init(g, next_random(g), true);
            g->state = DINO_RUNNING;
        }
        return ev;
    }
    if (g->state == DINO_READY) {
        if (!jump) {
            return ev;
        }
        g->state = DINO_RUNNING;
    }

    g->steps++;
    bool on_ground = g->height_fp == 0;
    if (jump && on_ground) {
        g->vy_fp = JUMP_VELOCITY;
        ev.jumped = true;
        on_ground = false;
    }
    if (!on_ground) {
        g->height_fp += g->vy_fp;
        g->vy_fp -= duck ? FAST_FALL : GRAVITY;
        if (g->height_fp <= 0) {
            g->height_fp = 0;
            g->vy_fp = 0;
        }
    }
    g->ducking = duck;

    /* Prędkość rośnie z dystansem: +1 px/krok co 600 px, do 10 px/krok. */
    g->speed_fp = START_SPEED + (int32_t)(g->distance * FP / 600u);
    if (g->speed_fp > MAX_SPEED) {
        g->speed_fp = MAX_SPEED;
    }

    uint32_t old_hundreds = g->score / 100u;
    g->distance += (uint32_t)(g->speed_fp / FP);
    g->score = g->distance / 8u;
    if (g->score / 100u != old_hundreds) {
        ev.milestone = true;
    }

    for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
        dino_obstacle_t *o = &g->obstacles[i];
        if (!o->active) {
            continue;
        }
        o->x_fp -= g->speed_fp;
        if (o->x_fp + FP * o->w < 0) {
            o->active = false;
        }
    }
    g->next_spawn_fp -= g->speed_fp;
    if (g->next_spawn_fp <= 0) {
        spawn(g);
    }

    dino_rect_t player = dino_player_rect(g);
    for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
        if (g->obstacles[i].active && overlaps(player, dino_obstacle_rect(&g->obstacles[i]))) {
            g->state = DINO_OVER;
            g->over_steps = 0;
            if (g->score > g->high_score) {
                g->high_score = g->score;
            }
            ev.crashed = true;
            break;
        }
    }
    return ev;
}
