/*
 * Własny silnik sieci int8: liczy dokładnie to, co plik TFLite, bez TensorFlow
 * Lite Micro. Wagi są w gesture_net_data.h, generowanym przez
 * tools/export_model_c.py po każdym treningu (tools/train_grid.py).
 */
#ifndef GESTURE_NET_H
#define GESTURE_NET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GN_INPUT_SIZE 96

/* Wyjście ostatniej warstwy: mapa height x width, w każdym polu channels wartości int8. */
typedef struct {
    const int8_t *values; /* ważne do następnego wywołania gesture_net_run */
    int height;
    int width;
    int channels;
    int32_t zero_point; /* wartość rzeczywista = (v - zero_point) * scale */
    float scale;
} gn_output_t;

/* Obraz 96x96 w skali szarości (0..255) -> mapa wyników sieci. */
gn_output_t gesture_net_run(const uint8_t *pixels);

/*
 * To samo po kawałku, żeby gra nie stała w miejscu przez cały czas liczenia:
 * start kopiuje obraz (potem można go nadpisać), każdy step liczy jedną warstwę
 * i zwraca 1 po ostatniej, wtedy wynik daje gesture_net_output.
 */
void gesture_net_start(const uint8_t *pixels);
int gesture_net_step(void);
int gesture_net_busy(void);
gn_output_t gesture_net_output(void);

#ifdef __cplusplus
}
#endif

#endif
