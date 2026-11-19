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
    if (n < SCOREBOARD_SIZE) {
        b->count[game] = (uint8_t)(n + 1);
    }
    return place + 1;
}

uint32_t scoreboard_best(const scoreboard_t *b, int game)
{
    if (game < 0 || game >= SCOREBOARD_GAMES || b->count[game] == 0) {
        return 0;
    }
    return b->top[game][0].score;
}
