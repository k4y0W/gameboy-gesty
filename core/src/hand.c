#include "hand.h"

#include <math.h>

hand_t hand_detect(const int8_t *grid, int height, int width, int32_t zero_point, float scale,
                   float threshold)
{
    static float object[HAND_MAX_CELLS];
    static float fist[HAND_MAX_CELLS];
    hand_t hand = {false, false, 0.5f, 0.5f, 0.0f};
    int cells = height * width;
    if (cells <= 0 || cells > HAND_MAX_CELLS) {
        return hand;
    }

    int best = 0;
    for (int i = 0; i < cells; i++) {
        float bg = (float)(grid[i * 3 + 0] - zero_point) * scale;
        float hd = (float)(grid[i * 3 + 1] - zero_point) * scale;
        float fs = (float)(grid[i * 3 + 2] - zero_point) * scale;
        float top = fmaxf(bg, fmaxf(hd, fs));
        float e_bg = expf(bg - top);
        float e_hd = expf(hd - top);
        float e_fs = expf(fs - top);
        float sum = e_bg + e_hd + e_fs;
        object[i] = (e_hd + e_fs) / sum;
        fist[i] = e_fs / sum;
        if (object[i] > object[best]) {
            best = i;
        }
    }

    hand.score = object[best];
    if (object[best] < threshold) {
        return hand;
    }

    int best_row = best / width;
    int best_col = best % width;
    float total = 0.0f;
    float sum_x = 0.0f;
    float sum_y = 0.0f;
    float sum_fist = 0.0f;
    for (int row = best_row - 1; row <= best_row + 1; row++) {
        for (int col = best_col - 1; col <= best_col + 1; col++) {
            if (row < 0 || row >= height || col < 0 || col >= width) {
                continue;
            }
            int i = row * width + col;
            /* Słabe pola obok nie ciągną środka w stronę szumu. */
            if (object[i] < 0.25f * object[best]) {
                continue;
            }
            total += object[i];
            sum_x += object[i] * ((float)col + 0.5f);
            sum_y += object[i] * ((float)row + 0.5f);
            sum_fist += fist[i];
        }
    }
    hand.found = true;
    hand.x = sum_x / total / (float)width;
    hand.y = sum_y / total / (float)height;
    /* Pięść, gdy w otoczeniu przeważa ona nad otwartą dłonią. */
    hand.fist = sum_fist > 0.5f * total;
    return hand;
}

gesture_t hand_zone(float x, float y, float dead_zone)
{
    float dx = x - 0.5f;
    float dy = y - 0.5f;
    if (fabsf(dx) < dead_zone && fabsf(dy) < dead_zone) {
        return GESTURE_NONE;
    }
    if (fabsf(dx) >= fabsf(dy)) {
        return dx < 0.0f ? GESTURE_LEFT : GESTURE_RIGHT;
    }
    return dy < 0.0f ? GESTURE_UP : GESTURE_DOWN;
}
