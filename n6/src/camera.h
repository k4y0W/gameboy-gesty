/*
 * Obraz z ESP32-CAM: klatki 96x96 w protokole z core/frame_protocol.h.
 *
 * CAMERA_LINK_SPI 0 (domyślnie, wszystko na złączach Arduino):
 *   UART: IO14 (TX ESP32) -> D0 (PD9, USART3 RX), 2 Mbaud. ESP32 nadaje bez przerwy,
 *   przerwanie wpisuje bajty do bufora, a camera_poll składa z nich klatki.
 * CAMERA_LINK_SPI 1 (wariant zapasowy):
 *   ESP32 jako slave na magistrali SPI ekranu: IO14 -> SCK, IO12 -> D12, IO15 -> D0.
 */
#ifndef CAMERA_H
#define CAMERA_H

#include <stdint.h>

#ifndef CAMERA_LINK_SPI
#define CAMERA_LINK_SPI 0
#endif

#define CAMERA_SIZE 96

typedef struct {
    uint32_t frames;    /* poprawne klatki */
    uint32_t bad;       /* uszkodzone ramki (zły nagłówek lub CRC) albo nieudane odczyty */
    uint32_t overflows; /* UART: bajty utracone, bo bufor był pełny */
    uint16_t last_seq;
} camera_stats_t;

void camera_init(void);

/*
 * Wywoływane w każdym obiegu pętli. want = 1: zwraca 1 i kopiuje do pixels nową klatkę,
 * gdy jest gotowa. want = 0 (menu): tylko opróżnia bufor, żeby nie zalegały stare dane.
 */
int camera_poll(uint32_t now, int want, uint8_t pixels[CAMERA_SIZE * CAMERA_SIZE]);

camera_stats_t camera_stats(void);

#endif
