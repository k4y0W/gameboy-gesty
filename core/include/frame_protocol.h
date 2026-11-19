/*
 * Protokół ramek obrazu ESP32-CAM -> odbiorca (STM32N6 lub Mac).
 *
 * Układ ramki (little-endian):
 *   0  A5 5A       znacznik początku
 *   2  u8          wersja protokołu
 *   3  u8          format piksela (1 = GRAY8)
 *   4  u16         numer ramki
 *   6  u16         szerokość
 *   8  u16         wysokość
 *   10 u16         CRC16 bajtów 0..9
 *   12 ...         piksele (szerokość * wysokość bajtów)
 *   .. u16         CRC16 pikseli
 */
#ifndef FRAME_PROTOCOL_H
#define FRAME_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FRAME_MAGIC_0 0xA5u
#define FRAME_MAGIC_1 0x5Au
#define FRAME_VERSION 1u
#define FRAME_FORMAT_GRAY8 1u
#define FRAME_HEADER_SIZE 12u
#define FRAME_CRC_SIZE 2u

uint16_t frame_crc16(const uint8_t *data, size_t len);

/* Zapisuje nagłówek i zwraca CRC16 pikseli, które nadawca wysyła po nich. */
uint16_t frame_encode_header(uint8_t header[FRAME_HEADER_SIZE], uint16_t seq,
                             uint16_t width, uint16_t height,
                             const uint8_t *pixels);

typedef enum {
    FRAME_PARSER_NEED_MORE = 0,
    FRAME_PARSER_FRAME_READY = 1,
} frame_parser_result_t;

typedef struct {
    uint8_t *pixels;     /* bufor na piksele należący do wywołującego */
    size_t capacity;     /* rozmiar bufora, większe ramki są odrzucane */
    uint8_t header[FRAME_HEADER_SIZE];
    size_t header_fill;
    size_t payload_len;
    size_t payload_fill;
    uint8_t crc_bytes[FRAME_CRC_SIZE];
    size_t crc_fill;
    uint16_t seq;
    uint16_t width;
    uint16_t height;
    uint32_t frames_ok;
    uint32_t header_errors;
    uint32_t payload_errors;
    int state;
} frame_parser_t;

void frame_parser_init(frame_parser_t *p, uint8_t *pixels, size_t capacity);

/*
 * Podaje jeden bajt. Po FRAME_PARSER_FRAME_READY piksele są w p->pixels
 * i pozostają tam do następnego wywołania tej funkcji.
 */
frame_parser_result_t frame_parser_feed(frame_parser_t *p, uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif
