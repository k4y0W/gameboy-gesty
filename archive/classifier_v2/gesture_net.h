/*
 * Własny silnik dla modelu gestów: liczy dokładnie to, co plik TFLite int8,
 * bez TensorFlow Lite Micro. Wagi są w gesture_net_data.h, generowanym przez
 * tools/export_model_c.py po każdym treningu.
 */
#ifndef GESTURE_NET_H
#define GESTURE_NET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GN_INPUT_SIZE 96
#define GN_CLASSES 6

/* Obraz 96x96 w skali szarości (0..255) -> wyjście ostatniej warstwy przed softmax. */
void gesture_net_run(const uint8_t *pixels, int8_t logits[GN_CLASSES]);

/* Zamienia wyjście sieci na prawdopodobieństwa i zwraca numer najbardziej prawdopodobnej klasy. */
int gesture_net_probabilities(const int8_t logits[GN_CLASSES], float probabilities[GN_CLASSES]);

#ifdef __cplusplus
}
#endif

#endif
