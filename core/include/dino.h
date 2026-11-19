/*
 * Logika gry Dino (jak w Chrome bez internetu), niezależna od sprzętu.
 * Jeden krok gry to 1/30 s. Pozycje są w pikselach ekranu 320x240,
 * a ruch liczony w stałym przecinku (1/256 piksela), więc gra jest powtarzalna.
 */
#ifndef DINO_GAME_H
#define DINO_GAME_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DINO_STEP_MS 33u
#define DINO_GROUND_Y 210 /* linia ziemi: dolna krawędź stóp */
#define DINO_X 24
#define DINO_W 20
#define DINO_H 22
#define DINO_DUCK_W 26
#define DINO_DUCK_H 12
#define DINO_MAX_OBSTACLES 4
#define DINO_SCREEN_W 320
#define DINO_BIRD_SCORE 150 /* od tego wyniku pojawiają się ptaki */

typedef enum {
    DINO_READY = 0,
    DINO_RUNNING,
    DINO_OVER,
} dino_state_t;

typedef enum {
    DINO_CACTUS_SMALL = 0,
    DINO_CACTUS_BIG,
    DINO_CACTUS_GROUP,
    DINO_BIRD,
} dino_kind_t;

typedef struct {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
} dino_rect_t;

typedef struct {
    bool active;
    uint8_t kind;
    int32_t x_fp; /* lewa krawędź, 1/256 px */
    int16_t y;    /* górna krawędź */
    int16_t w;
    int16_t h;
} dino_obstacle_t;

typedef struct {
    dino_state_t state;
    int32_t height_fp; /* wysokość stóp nad ziemią, >= 0 */
    int32_t vy_fp;     /* prędkość w górę na krok */
    bool ducking;
    int32_t speed_fp;  /* przesunięcie przeszkód na krok */
    uint32_t distance; /* przebyte piksele */
    uint32_t score;
    uint32_t high_score;
    int32_t next_spawn_fp; /* ile jeszcze do następnej przeszkody */
    uint32_t steps;
    uint32_t over_steps; /* kroki od kolizji: chwila przerwy przed restartem */
    uint32_t rng;
    dino_obstacle_t obstacles[DINO_MAX_OBSTACLES];
} dino_t;

typedef struct {
    bool jumped;
    bool crashed;
    bool milestone; /* co 100 punktów */
} dino_events_t;

/* Nowa gra w stanie READY. Rekord (high_score) zostaje, jeśli struktura już go miała. */
void dino_init(dino_t *g, uint32_t seed, bool keep_high_score);

/*
 * Jeden krok gry. jump: naciśnięto skok (zbocze, nie trzymanie); w READY i po
 * przegranej uruchamia grę. duck: trzymane schylenie; w powietrzu przyspiesza opadanie.
 */
dino_events_t dino_step(dino_t *g, bool jump, bool duck);

/* Prostokąt dinozaura na ekranie (zależy od skoku i schylenia). */
dino_rect_t dino_player_rect(const dino_t *g);

/* Prostokąt przeszkody na ekranie. */
dino_rect_t dino_obstacle_rect(const dino_obstacle_t *o);

#ifdef __cplusplus
}
#endif

#endif
