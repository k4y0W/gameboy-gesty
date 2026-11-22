#include "scoreboard.h"

#include <string.h>

void scoreboard_init(scoreboard_t *b)
{
    memset(b, 0, sizeof(*b));
}

int scoreboard_add(scoreboard_t *b, int game, uint32_t score)
{
    if (game < 0 || game >= SCOREBOARD_GAMES) {
        return 0;
    }
    uint16_t round = ++b->rounds[game];
    score_entry_t *top = b->top[game];
    int n = b->count[game];

    /* Przy równym wyniku wyżej zostaje wcześniejsza rozgrywka. */
    int place = 0;
    while (place < n && top[place].score >= score) {
        place++;
    }
    if (place >= SCOREBOARD_SIZE) {
        return 0;
    }
    int last = n < SCOREBOARD_SIZE ? n : SCOREBOARD_SIZE - 1;
    for (int i = last; i > place; i--) {
        top[i] = top[i - 1];
    }
    top[place].score = score;
    top[place].round = round;
    top[place].name[0] = '\0';
    if (n < SCOREBOARD_SIZE) {
        b->count[game] = (uint8_t)(n + 1);
    }
    if (place == 0 && score > 0) {
        b->has_photo[game] = 0;
    }
    return place + 1;
}

void scoreboard_set_name(scoreboard_t *b, int game, int place, const char *name)
{
    if (game < 0 || game >= SCOREBOARD_GAMES || place < 1 || place > b->count[game]) {
        return;
    }
    char *dst = b->top[game][place - 1].name;
    if (name == NULL) {
        dst[0] = '\0';
        return;
    }
    int i = 0;
    while (i < SCOREBOARD_NAME_MAX && name[i] != '\0') {
        dst[i] = name[i];
        i++;
    }
    dst[i] = '\0';
}

void scoreboard_downsample_photo(const uint8_t src[SCOREBOARD_PHOTO_SRC * SCOREBOARD_PHOTO_SRC],
                                 uint8_t dst[SCOREBOARD_PHOTO_SIZE * SCOREBOARD_PHOTO_SIZE])
{
    for (int y = 0; y < SCOREBOARD_PHOTO_SIZE; y++) {
        const uint8_t *r0 = &src[(y * 2) * SCOREBOARD_PHOTO_SRC];
        const uint8_t *r1 = &src[(y * 2 + 1) * SCOREBOARD_PHOTO_SRC];
        uint8_t *out = &dst[y * SCOREBOARD_PHOTO_SIZE];
        for (int x = 0; x < SCOREBOARD_PHOTO_SIZE; x++) {
            unsigned sum = (unsigned)r0[x * 2] + r0[x * 2 + 1] + r1[x * 2] + r1[x * 2 + 1];
            out[x] = (uint8_t)((sum + 2u) >> 2);
        }
    }
}

void scoreboard_set_photo(scoreboard_t *b, int game,
                          const uint8_t src96[SCOREBOARD_PHOTO_SRC * SCOREBOARD_PHOTO_SRC])
{
    if (game < 0 || game >= SCOREBOARD_GAMES || src96 == NULL) {
        return;
    }
    scoreboard_downsample_photo(src96, b->record_photo[game]);
    b->has_photo[game] = 1;
}

void scoreboard_clear_photo(scoreboard_t *b, int game)
{
    if (game < 0 || game >= SCOREBOARD_GAMES) {
        return;
    }
    b->has_photo[game] = 0;
}

uint32_t scoreboard_best(const scoreboard_t *b, int game)
{
    if (game < 0 || game >= SCOREBOARD_GAMES || b->count[game] == 0) {
        return 0;
    }
    return b->top[game][0].score;
}
