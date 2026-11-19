#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_protocol.h"
#include "gesture.h"
#include "hand.h"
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

    if (failures) {
        printf("%d testow nie przeszlo\n", failures);
        return EXIT_FAILURE;
    }
    printf("OK\n");
    return EXIT_SUCCESS;
}
