#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_protocol.h"
#include "gesture.h"
#include "dino.h"
#include "hand.h"
#include "name_entry.h"
#include "scoreboard.h"
#include "snake.h"

static int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("BLAD %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

enum { W = 96, H = 96, PIXELS = W * H, WIRE = FRAME_HEADER_SIZE + PIXELS + FRAME_CRC_SIZE };

static size_t build_frame(uint8_t *out, uint16_t seq, uint8_t fill)
{
    memset(out + FRAME_HEADER_SIZE, fill, PIXELS);
    uint16_t crc = frame_encode_header(out, seq, W, H, out + FRAME_HEADER_SIZE);
    out[FRAME_HEADER_SIZE + PIXELS] = (uint8_t)(crc & 0xFF);
    out[FRAME_HEADER_SIZE + PIXELS + 1] = (uint8_t)(crc >> 8);
    return WIRE;
}

static int feed_all(frame_parser_t *p, const uint8_t *data, size_t len, uint16_t *last_seq)
{
    int frames = 0;
    for (size_t i = 0; i < len; i++) {
        if (frame_parser_feed(p, data[i]) == FRAME_PARSER_FRAME_READY) {
            frames++;
            if (last_seq) {
                *last_seq = p->seq;
            }
        }
    }
    return frames;
}

static void test_crc_vector(void)
{
    /* Standardowy wektor kontrolny CRC-16/CCITT-FALSE. */
    CHECK(frame_crc16((const uint8_t *)"123456789", 9) == 0x29B1);
}

static void test_parser_clean_and_garbage(void)
{
    static uint8_t rx[PIXELS], wire[WIRE];
    frame_parser_t p;
    frame_parser_init(&p, rx, sizeof(rx));
    build_frame(wire, 7, 0x42);

    uint16_t seq = 0;
    CHECK(feed_all(&p, wire, WIRE, &seq) == 1);
    CHECK(seq == 7);
    CHECK(p.width == W && p.height == H);
    CHECK(rx[0] == 0x42 && rx[PIXELS - 1] == 0x42);

    /* Śmieci przed ramką, np. logi bootloadera ESP32 i fałszywe znaczniki. */
    static const uint8_t junk[] = {'r', 's', 't', 0xA5, 0xA5, 0x5A, 0x01, 0xFF, 0xA5};
    CHECK(feed_all(&p, junk, sizeof(junk), NULL) == 0);
    build_frame(wire, 8, 0x11);
    /* Fałszywy nagłówek zjada najwyżej bajty do swojego rozmiaru. */
    int frames = feed_all(&p, wire, WIRE, &seq);
    CHECK(frames == 1);
    CHECK(seq == 8);
}

static void test_parser_magic_inside_bad_header(void)
{
    static uint8_t rx[PIXELS], wire[WIRE];
    frame_parser_t p;
    frame_parser_init(&p, rx, sizeof(rx));
    build_frame(wire, 21, 0x33);

    /* Urwany nagłówek, po którym od razu zaczyna się poprawna ramka. */
    CHECK(feed_all(&p, wire, 5, NULL) == 0);
    uint16_t seq = 0;
    CHECK(feed_all(&p, wire, WIRE, &seq) == 1);
    CHECK(seq == 21);
    CHECK(p.header_errors >= 1);
}

static void test_parser_corruption(void)
{
    static uint8_t rx[PIXELS], wire[WIRE];
    frame_parser_t p;
    frame_parser_init(&p, rx, sizeof(rx));

    build_frame(wire, 1, 0x55);
    wire[FRAME_HEADER_SIZE + 100] ^= 0x01;
    CHECK(feed_all(&p, wire, WIRE, NULL) == 0);
    CHECK(p.payload_errors == 1);

    build_frame(wire, 2, 0x55);
    wire[6] ^= 0x01; /* uszkodzona szerokość */
    CHECK(feed_all(&p, wire, WIRE, NULL) == 0);
    CHECK(p.header_errors >= 1);

    build_frame(wire, 3, 0x66);
    uint16_t seq = 0;
    CHECK(feed_all(&p, wire, WIRE, &seq) == 1);
    CHECK(seq == 3);
}

static void test_parser_rejects_oversize(void)
{
    static uint8_t rx[16], wire[WIRE];
    frame_parser_t p;
    frame_parser_init(&p, rx, sizeof(rx)); /* bufor mniejszy niż ramka */
    build_frame(wire, 1, 0x77);
    CHECK(feed_all(&p, wire, WIRE, NULL) == 0);
    CHECK(p.header_errors >= 1);
}

static void test_filter(void)
{
    gesture_filter_t f;
    gesture_t e = GESTURE_NONE;
    gesture_filter_init(&f, 180, 3);

    CHECK(!gesture_filter_update(&f, GESTURE_UP, 200, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_UP, 200, &e));
    CHECK(gesture_filter_update(&f, GESTURE_UP, 200, &e) && e == GESTURE_UP);
    /* Trzymanie gestu nie wysyła kolejnych zdarzeń. */
    CHECK(!gesture_filter_update(&f, GESTURE_UP, 200, &e));

    /* Niska pewność przerywa odliczanie. */
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 100, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(gesture_filter_update(&f, GESTURE_LEFT, 200, &e) && e == GESTURE_LEFT);

    /* Ten sam gest działa znów dopiero po stabilnym opuszczeniu dłoni. */
    for (int i = 0; i < 3; i++) {
        CHECK(!gesture_filter_update(&f, GESTURE_NONE, 200, &e));
    }
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(gesture_filter_update(&f, GESTURE_LEFT, 200, &e) && e == GESTURE_LEFT);

    /* Pojedyncza błędna klatka nie wyzwala gestu. */
    CHECK(!gesture_filter_update(&f, GESTURE_RIGHT, 255, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
    CHECK(!gesture_filter_update(&f, GESTURE_LEFT, 200, &e));
}

static void test_snake_states(void)
{
    static snake_t g;
    snake_init(&g, 1, false);
    CHECK(g.state == SNAKE_READY);
    CHECK(!snake_step(&g).moved);

    snake_handle_gesture(&g, GESTURE_FIST);
    CHECK(g.state == SNAKE_RUNNING);
    snake_handle_gesture(&g, GESTURE_FIST);
    CHECK(g.state == SNAKE_PAUSED);
    CHECK(!snake_step(&g).moved);
    snake_handle_gesture(&g, GESTURE_FIST);
    CHECK(g.state == SNAKE_RUNNING);
}

static void test_snake_no_reverse(void)
{
    static snake_t g;
    snake_init(&g, 1, false);
    snake_handle_gesture(&g, GESTURE_FIST);
    int8_t x = g.body[g.head].x;

    snake_handle_gesture(&g, GESTURE_LEFT); /* wąż jedzie w prawo */
    snake_changes_t c = snake_step(&g);
    CHECK(c.moved && c.head.x == x + 1);

    /* Góra i zaraz lewo w jednym kroku nie mogą dać zawrócenia. */
    snake_handle_gesture(&g, GESTURE_UP);
    snake_handle_gesture(&g, GESTURE_LEFT);
    c = snake_step(&g);
    CHECK(c.moved && g.state == SNAKE_RUNNING);
}

static void test_snake_wall(void)
{
    static snake_t g;
    snake_init(&g, 1, false);
    snake_handle_gesture(&g, GESTURE_FIST);
    for (int i = 0; i < SNAKE_WIDTH + 1 && g.state == SNAKE_RUNNING; i++) {
        snake_step(&g);
    }
    CHECK(g.state == SNAKE_GAME_OVER);
    snake_handle_gesture(&g, GESTURE_FIST);
    CHECK(g.state == SNAKE_READY);
    CHECK(g.score == 0 && g.length == 3);

    snake_init(&g, 1, true);
    snake_handle_gesture(&g, GESTURE_FIST);
    for (int i = 0; i < SNAKE_WIDTH * 3; i++) {
        /* Jedzenie z tej samej linii też jest w porządku, wąż tylko rośnie. */
        snake_step(&g);
        if (g.state != SNAKE_RUNNING) {
            break;
        }
    }
    CHECK(g.state == SNAKE_RUNNING || g.length > SNAKE_WIDTH / 2);
}

static void test_snake_eat_and_self_collision(void)
{
    static snake_t g;
    snake_init(&g, 1, false);
    snake_handle_gesture(&g, GESTURE_FIST);

    /* Jedzenie tuż przed głową. */
    snake_cell_t h = g.body[g.head];
    g.food.x = (int8_t)(h.x + 1);
    g.food.y = h.y;
    snake_changes_t c = snake_step(&g);
    CHECK(c.ate && c.has_food && !c.has_cleared);
    CHECK(g.length == 4 && g.score == 1);
    CHECK(!g.occupied[g.food.y][g.food.x]);

    /* Bez jedzenia ogon znika, a długość zostaje. */
    g.food.x = 0;
    g.food.y = 0;
    uint16_t len = g.length;
    c = snake_step(&g);
    CHECK(c.moved && c.has_cleared && g.length == len);

    /* Skręt w kółko przy długości 5 kończy się zderzeniem z własnym ciałem. */
    h = g.body[g.head];
    g.food.x = (int8_t)(h.x + 1);
    g.food.y = h.y;
    snake_step(&g);
    CHECK(g.length == 5);
    g.food.x = 0;
    g.food.y = 0;
    snake_handle_gesture(&g, GESTURE_DOWN);
    snake_step(&g);
    snake_handle_gesture(&g, GESTURE_LEFT);
    snake_step(&g);
    snake_handle_gesture(&g, GESTURE_UP);
    snake_step(&g);
    CHECK(g.state == SNAKE_GAME_OVER);
}

static void test_snake_tail_follow(void)
{
    /* Długość 4 w kwadracie: głowa wchodzi na pole opuszczane przez ogon. */
    static snake_t g;
    snake_init(&g, 1, false);
    snake_handle_gesture(&g, GESTURE_FIST);
    snake_cell_t h = g.body[g.head];
    g.food.x = (int8_t)(h.x + 1);
    g.food.y = h.y;
    snake_step(&g);
    CHECK(g.length == 4);
    g.food.x = 0;
    g.food.y = 0;

    snake_handle_gesture(&g, GESTURE_DOWN);
    snake_step(&g);
    snake_handle_gesture(&g, GESTURE_LEFT);
    snake_step(&g);
    snake_handle_gesture(&g, GESTURE_UP);
    snake_changes_t c = snake_step(&g);
    CHECK(g.state == SNAKE_RUNNING);
    CHECK(c.moved && !c.has_cleared);
    CHECK(g.occupied[c.head.y][c.head.x]);
}

/* Długa losowa gra: licznik zajętych pól musi zawsze zgadzać się z długością. */
static void test_snake_invariants(void)
{
    static snake_t g;
    uint32_t r = 12345;
    for (uint32_t seed = 1; seed <= 200; seed++) {
        snake_init(&g, seed, (seed & 1) != 0);
        snake_handle_gesture(&g, GESTURE_FIST);
        for (int step = 0; step < 3000 && g.state == SNAKE_RUNNING; step++) {
            r = r * 1103515245u + 12345u;
            snake_handle_gesture(&g, (gesture_t)(GESTURE_UP + ((r >> 16) % 4)));
            snake_step(&g);

            int used = 0;
            for (int y = 0; y < SNAKE_HEIGHT; y++) {
                for (int x = 0; x < SNAKE_WIDTH; x++) {
                    used += g.occupied[y][x];
                }
            }
            if (used != g.length) {
                CHECK(used == g.length);
                return;
            }
            if (g.state == SNAKE_RUNNING && g.occupied[g.food.y][g.food.x]) {
                CHECK(!"jedzenie na wezu");
                return;
            }
        }
    }
}

/* Cała ścieżka bez sprzętu: bajty z UART -> ramka -> klasyfikator -> filtr -> gra. */
static void test_pipeline(void)
{
    static uint8_t rx[PIXELS], wire[WIRE];
    static snake_t g;
    frame_parser_t p;
    gesture_filter_t f;
    frame_parser_init(&p, rx, sizeof(rx));
    gesture_filter_init(&f, 180, 3);
    snake_init(&g, 3, true);

    /* Sztuczny klasyfikator: wartość piksela to numer klasy. */
    static const uint8_t script[] = {
        GESTURE_FIST, GESTURE_FIST, GESTURE_FIST, GESTURE_NONE, GESTURE_NONE, GESTURE_NONE,
        GESTURE_DOWN, GESTURE_DOWN, GESTURE_DOWN,
    };
    for (size_t i = 0; i < sizeof(script); i++) {
        build_frame(wire, (uint16_t)i, script[i]);
        for (size_t j = 0; j < WIRE; j++) {
            if (frame_parser_feed(&p, wire[j]) == FRAME_PARSER_FRAME_READY) {
                gesture_t e;
                if (gesture_filter_update(&f, (gesture_t)rx[0], 220, &e)) {
                    snake_handle_gesture(&g, e);
                }
            }
        }
    }
    CHECK(g.state == SNAKE_RUNNING);
    CHECK(g.next_x == 0 && g.next_y == 1);
}

/* Siatka 12x12: wszędzie pewne tło, wybrane pola z dłonią lub pięścią. */
static void fill_background(int8_t *grid)
{
    for (int i = 0; i < 144; i++) {
        grid[i * 3 + 0] = 80;
        grid[i * 3 + 1] = -80;
        grid[i * 3 + 2] = -80;
    }
}

static void test_hand_detect(void)
{
    static int8_t grid[144 * 3];
    const float scale = 0.05f;

    fill_background(grid);
    hand_t h = hand_detect(grid, 12, 12, 0, scale, 0.5f);
    CHECK(!h.found);
    CHECK(h.score < 0.01f);

    /* Dłoń w polu (wiersz 5, kolumna 10): prawa strona, prawie na środku w pionie. */
    grid[(5 * 12 + 10) * 3 + 0] = -80;
    grid[(5 * 12 + 10) * 3 + 1] = 80;
    h = hand_detect(grid, 12, 12, 0, scale, 0.5f);
    CHECK(h.found && !h.fist);
    CHECK(h.x > 10.4f / 12 && h.x < 10.6f / 12);
    CHECK(h.y > 5.4f / 12 && h.y < 5.6f / 12);
    CHECK(hand_zone(h.x, h.y, 0.15f) == GESTURE_RIGHT);

    /* Równie pewne pole obok przesuwa środek na granicę między nimi. */
    grid[(5 * 12 + 11) * 3 + 0] = -80;
    grid[(5 * 12 + 11) * 3 + 1] = 80;
    h = hand_detect(grid, 12, 12, 0, scale, 0.5f);
    CHECK(h.x > 10.9f / 12 && h.x < 11.1f / 12);

    /* Pięść w lewym górnym rogu; poprzednia dłoń jest słabsza. */
    fill_background(grid);
    grid[(5 * 12 + 10) * 3 + 0] = 0;
    grid[(5 * 12 + 10) * 3 + 1] = 10;
    grid[(1 * 12 + 1) * 3 + 0] = -80;
    grid[(1 * 12 + 1) * 3 + 2] = 80;
    h = hand_detect(grid, 12, 12, 0, scale, 0.5f);
    CHECK(h.found && h.fist);
    CHECK(h.x < 0.2f && h.y < 0.2f);

    /* Punkt zerowy różny od 0: te same wartości przesunięte o zp dają ten sam wynik. */
    for (int i = 0; i < 144 * 3; i++) {
        grid[i] = (int8_t)(grid[i] / 2 + 5);
    }
    h = hand_detect(grid, 12, 12, 5, scale * 2, 0.5f);
    CHECK(h.found && h.fist && h.x < 0.2f);

    CHECK(!hand_detect(grid, 20, 20, 0, scale, 0.5f).found); /* za duża siatka */
}

static void test_hand_zone(void)
{
    CHECK(hand_zone(0.5f, 0.5f, 0.15f) == GESTURE_NONE);
    CHECK(hand_zone(0.6f, 0.4f, 0.15f) == GESTURE_NONE);
    CHECK(hand_zone(0.1f, 0.5f, 0.15f) == GESTURE_LEFT);
    CHECK(hand_zone(0.9f, 0.6f, 0.15f) == GESTURE_RIGHT);
    CHECK(hand_zone(0.55f, 0.1f, 0.15f) == GESTURE_UP);
    CHECK(hand_zone(0.4f, 0.95f, 0.15f) == GESTURE_DOWN);
    CHECK(hand_zone(0.2f, 0.25f, 0.15f) == GESTURE_LEFT);  /* bliżej osi poziomej */
    CHECK(hand_zone(0.25f, 0.2f, 0.15f) == GESTURE_UP);
}

static void test_dino_ready_and_jump(void)
{
    static dino_t g;
    dino_init(&g, 1, false);
    dino_step(&g, false, false);
    CHECK(g.state == DINO_READY && g.distance == 0);

    dino_events_t ev = dino_step(&g, true, false); /* skok uruchamia grę i od razu skacze */
    CHECK(g.state == DINO_RUNNING && ev.jumped);
    int max_lift = 0;
    int steps = 0;
    do {
        dino_step(&g, false, false);
        int lift = DINO_GROUND_Y - DINO_H - dino_player_rect(&g).y;
        if (lift > max_lift) {
            max_lift = lift;
        }
        steps++;
    } while (g.height_fp > 0 && steps < 100);
    CHECK(g.height_fp == 0);
    CHECK(max_lift > 60 && max_lift < 85); /* ponad kaktus, poniżej podglądu kamery */
    CHECK(steps > 25 && steps < 40);
}

static void test_dino_duck_and_fast_fall(void)
{
    static dino_t g;
    dino_init(&g, 2, false);
    dino_step(&g, true, false);
    dino_step(&g, false, false);
    int normal = 0;
    int fast = 0;
    dino_t copy = g;
    while (g.height_fp > 0 && normal < 100) {
        dino_step(&g, false, false);
        normal++;
    }
    while (copy.height_fp > 0 && fast < 100) {
        dino_step(&copy, false, true);
        fast++;
    }
    CHECK(fast < normal);
    dino_step(&copy, false, true);
    CHECK(dino_player_rect(&copy).h == DINO_DUCK_H);
    dino_step(&copy, false, false);
    CHECK(dino_player_rect(&copy).h == DINO_H);
}

static void test_dino_crash_and_restart(void)
{
    static dino_t g;
    dino_init(&g, 3, false);
    dino_step(&g, true, false);
    int steps = 0;
    while (g.state == DINO_RUNNING && steps < 5000) {
        dino_step(&g, false, false); /* bez skakania pierwszy kaktus musi trafić */
        steps++;
    }
    CHECK(g.state == DINO_OVER);
    CHECK(g.high_score == g.score && g.score > 0);
    uint32_t record = g.high_score;
    dino_step(&g, true, false);
    CHECK(g.state == DINO_OVER); /* za wcześnie: chwila przerwy po kolizji */
    for (int i = 0; i < 20; i++) {
        dino_step(&g, false, false);
    }
    dino_step(&g, true, false);
    CHECK(g.state == DINO_RUNNING && g.score == 0 && g.high_score == record);
}

/* Automatyczny gracz: skacze przed kaktusem i niskim ptakiem, schyla się pod średnim. */
static void test_dino_playable(void)
{
    static dino_t g;
    dino_init(&g, 4, false);
    dino_step(&g, true, false);
    bool saw_bird = false;
    for (int step = 0; step < 6000 && g.state == DINO_RUNNING; step++) {
        bool jump = false;
        bool duck = false;
        int speed = g.speed_fp / 256;
        for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
            const dino_obstacle_t *o = &g.obstacles[i];
            if (!o->active) {
                continue;
            }
            dino_rect_t r = dino_obstacle_rect(o);
            int ahead = r.x - (DINO_X + DINO_W);
            int bottom = DINO_GROUND_Y - (r.y + r.h);
            if (o->kind == DINO_BIRD) {
                saw_bird = true;
            }
            if (ahead < -r.w || ahead > speed * 12) {
                continue;
            }
            if (o->kind == DINO_BIRD && bottom >= 30) {
                continue;
            }
            if (o->kind == DINO_BIRD && bottom >= 14) {
                duck = true;
            } else if (ahead < speed * 6 + 4) {
                jump = true;
            }
        }
        dino_step(&g, jump, duck);
        for (int i = 0; i < DINO_MAX_OBSTACLES; i++) {
            CHECK(!g.obstacles[i].active || g.obstacles[i].w > 0);
        }
    }
    CHECK(g.state == DINO_RUNNING); /* przeszkody da się zawsze ominąć */
    CHECK(g.score > 1000);
    CHECK(saw_bird);
    CHECK(g.speed_fp == 256 * 10);
}

static void test_scoreboard(void)
{
    static scoreboard_t b;
    scoreboard_init(&b);
    CHECK(scoreboard_best(&b, 0) == 0);
    CHECK(scoreboard_add(&b, 0, 30) == 1);
    CHECK(scoreboard_add(&b, 0, 50) == 1);
    CHECK(scoreboard_add(&b, 0, 40) == 2);
    CHECK(scoreboard_add(&b, 0, 40) == 3); /* remis: wcześniejsza rozgrywka zostaje wyżej */
    CHECK(b.top[0][1].round == 3 && b.top[0][2].round == 4);
    CHECK(scoreboard_add(&b, 0, 10) == 5);
    CHECK(b.count[0] == 5);
    CHECK(scoreboard_add(&b, 0, 5) == 0);  /* za słaby, lista pełna */
    CHECK(scoreboard_add(&b, 0, 45) == 2); /* wypycha najsłabszy */
    CHECK(b.count[0] == 5 && b.top[0][4].score == 30);
    CHECK(b.top[0][0].score == 50 && b.top[0][0].round == 2);
    CHECK(b.rounds[0] == 7);
    CHECK(scoreboard_best(&b, 0) == 50);
    CHECK(scoreboard_best(&b, 1) == 0); /* gry mają osobne listy */
    CHECK(scoreboard_add(&b, 1, 0) == 1);
    CHECK(scoreboard_add(&b, 2, 100) == 0); /* nie ma takiej gry */
    for (int i = 0; i + 1 < 5; i++) {
        CHECK(b.top[0][i].score >= b.top[0][i + 1].score);
    }
}

static void test_scoreboard_names_and_photo(void)
{
    static scoreboard_t b;
    static uint8_t src[SCOREBOARD_PHOTO_SRC * SCOREBOARD_PHOTO_SRC];
    static uint8_t dst[SCOREBOARD_PHOTO_SIZE * SCOREBOARD_PHOTO_SIZE];
    scoreboard_init(&b);

    /* Skalowanie 96x96 -> 48x48: uśrednianie bloków 2x2. */
    memset(src, 0, sizeof(src));
    src[0] = 100;
    src[1] = 200;
    src[SCOREBOARD_PHOTO_SRC + 0] = 100;
    src[SCOREBOARD_PHOTO_SRC + 1] = 200;
    scoreboard_downsample_photo(src, dst);
    CHECK(dst[0] == 150);
    CHECK(dst[1] == 0);

    /* Rekordzista dostaje nick i zdjęcie. */
    int p1 = scoreboard_add(&b, 0, 20);
    CHECK(p1 == 1 && !b.has_photo[0]);
    scoreboard_set_name(&b, 0, p1, "ALA");
    scoreboard_set_photo(&b, 0, src);
    CHECK(strcmp(b.top[0][0].name, "ALA") == 0);
    CHECK(b.has_photo[0] == 1 && b.record_photo[0][0] == 150);

    /* Słabszy wynik w top 5 przesuwa wpisy, ale nie kasuje zdjęcia rekordzisty. */
    int p2 = scoreboard_add(&b, 0, 10);
    CHECK(p2 == 2 && b.has_photo[0] == 1);
    scoreboard_set_name(&b, 0, p2, "BARDZODLUGINICK");
    CHECK(strcmp(b.top[0][1].name, "BARDZODL") == 0); /* przycięte do 8 znaków */

    /* Nowy rekord przesuwa starą ALA na miejsce 2 i zeruje stare zdjęcie. */
    int p3 = scoreboard_add(&b, 0, 50);
    CHECK(p3 == 1 && b.has_photo[0] == 0);
    CHECK(strcmp(b.top[0][1].name, "ALA") == 0);
    CHECK(strcmp(b.top[0][2].name, "BARDZODL") == 0);
    scoreboard_set_name(&b, 0, p3, "OLA");
    CHECK(strcmp(b.top[0][0].name, "OLA") == 0);

    scoreboard_set_photo(&b, 0, src);
    CHECK(b.has_photo[0] == 1);
    scoreboard_clear_photo(&b, 0);
    CHECK(b.has_photo[0] == 0);
}

static void test_name_entry(void)
{
    name_entry_t e;
    name_entry_init(&e);
    CHECK(e.len == 0 && e.row == 0 && e.col == 0 && !e.done);
    CHECK(name_entry_key_char(0, 0) == 'A');
    CHECK(name_entry_key_char(3, 8) == '9');

    /* Zawijanie w lewo/prawo i w górę/dół. */
    CHECK(name_entry_handle(&e, NAME_ACT_LEFT) == NAME_RES_MOVED);
    CHECK(e.row == 0 && e.col == NAME_ENTRY_COLS - 1); /* 'I' */
    CHECK(name_entry_handle(&e, NAME_ACT_RIGHT) == NAME_RES_MOVED);
    CHECK(e.row == 0 && e.col == 0); /* z powrotem 'A' */
    CHECK(name_entry_handle(&e, NAME_ACT_UP) == NAME_RES_MOVED);
    CHECK(e.row == NAME_ENTRY_CHAR_ROWS && e.col == 0); /* SPACJA */
    CHECK(name_entry_handle(&e, NAME_ACT_LEFT) == NAME_RES_MOVED);
    CHECK(e.row == NAME_ENTRY_CHAR_ROWS && e.col == 2); /* OK */
    CHECK(name_entry_handle(&e, NAME_ACT_DOWN) == NAME_RES_MOVED);
    CHECK(e.row == 0 && e.col == 7); /* zawinięcie z rzędu akcji do wiersza 0 */

    /* Wpisywanie znaków, spacji, usuwanie i limit 8 znaków. */
    name_entry_init(&e);
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_TYPED); /* 'A' */
    CHECK(name_entry_handle(&e, NAME_ACT_RIGHT) == NAME_RES_MOVED);
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_TYPED); /* 'B' */
    CHECK(strcmp(e.text, "AB") == 0);
    CHECK(name_entry_handle(&e, NAME_ACT_BACK) == NAME_RES_DELETED);
    CHECK(strcmp(e.text, "A") == 0);

    /* Spacja z rzędu akcji. */
    CHECK(name_entry_handle(&e, NAME_ACT_UP) == NAME_RES_MOVED);
    CHECK(e.row == NAME_ENTRY_CHAR_ROWS && e.col == 0);
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_TYPED);
    CHECK(strcmp(e.text, "A ") == 0);

    /* Przycisk USUN w rzędzie akcji. */
    CHECK(name_entry_handle(&e, NAME_ACT_RIGHT) == NAME_RES_MOVED);
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_DELETED);
    CHECK(strcmp(e.text, "A") == 0);

    /* Dopełnienie do limitu 8 znaków i próba wpisania 9-tego. */
    CHECK(name_entry_handle(&e, NAME_ACT_DOWN) == NAME_RES_MOVED);
    for (int i = 0; i < 7; i++) {
        CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_TYPED);
    }
    CHECK(e.len == NAME_ENTRY_MAX);
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_NONE);
    CHECK(e.len == NAME_ENTRY_MAX);

    /* Zatwierdzenie przez START. */
    CHECK(name_entry_handle(&e, NAME_ACT_CONFIRM) == NAME_RES_DONE);
    CHECK(e.done && e.len == NAME_ENTRY_MAX);

    /* Pusty nick (albo same spacje) po OK zapisuje się jako GRACZ. */
    name_entry_init(&e);
    CHECK(name_entry_handle(&e, NAME_ACT_UP) == NAME_RES_MOVED);     /* SPACJA */
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_TYPED); /* " " */
    CHECK(name_entry_handle(&e, NAME_ACT_LEFT) == NAME_RES_MOVED);   /* OK */
    CHECK(name_entry_handle(&e, NAME_ACT_SELECT) == NAME_RES_DONE);
    CHECK(strcmp(e.text, "GRACZ") == 0);

    /* B na pustym nicku kończy i wpisuje GRACZ. */
    name_entry_init(&e);
    CHECK(name_entry_handle(&e, NAME_ACT_BACK) == NAME_RES_DONE);
    CHECK(strcmp(e.text, "GRACZ") == 0);
}

int main(void)
{
    test_crc_vector();
    test_parser_clean_and_garbage();
    test_parser_magic_inside_bad_header();
    test_parser_corruption();
    test_parser_rejects_oversize();
    test_filter();
    test_snake_states();
    test_snake_no_reverse();
    test_snake_wall();
    test_snake_eat_and_self_collision();
    test_snake_tail_follow();
    test_snake_invariants();
    test_pipeline();
    test_hand_detect();
    test_hand_zone();
    test_dino_ready_and_jump();
    test_dino_duck_and_fast_fall();
    test_dino_crash_and_restart();
    test_dino_playable();
    test_scoreboard();
    test_scoreboard_names_and_photo();
    test_name_entry();

    if (failures) {
        printf("%d testow nie przeszlo\n", failures);
        return EXIT_FAILURE;
    }
    printf("OK\n");
    return EXIT_SUCCESS;
}
