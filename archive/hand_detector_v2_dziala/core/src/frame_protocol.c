#include "frame_protocol.h"

#include <string.h>

enum { ST_HEADER = 0, ST_PAYLOAD, ST_CRC };

/* CRC-16/CCITT-FALSE. Tablica jest stała, żeby liczenie 9 KB nie obciążało pętli. */
static uint16_t crc_step(uint16_t crc, uint8_t byte)
{
    crc ^= (uint16_t)((uint16_t)byte << 8);
    for (int i = 0; i < 8; i++) {
        crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
    }
    return crc;
}

static const uint16_t *crc_table(void)
{
    static uint16_t table[256];
    static int ready = 0;
    if (!ready) {
        for (int i = 0; i < 256; i++) {
            table[i] = crc_step(0, (uint8_t)i);
        }
        ready = 1;
    }
    return table;
}

uint16_t frame_crc16(const uint8_t *data, size_t len)
{
    const uint16_t *table = crc_table();
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)((crc << 8) ^ table[(uint8_t)((crc >> 8) ^ data[i])]);
    }
    return crc;
}

static void put_u16(uint8_t *dst, uint16_t value)
{
    dst[0] = (uint8_t)(value & 0xFFu);
    dst[1] = (uint8_t)(value >> 8);
}

static uint16_t get_u16(const uint8_t *src)
{
    return (uint16_t)(src[0] | ((uint16_t)src[1] << 8));
}

uint16_t frame_encode_header(uint8_t header[FRAME_HEADER_SIZE], uint16_t seq,
                             uint16_t width, uint16_t height,
                             const uint8_t *pixels)
{
    header[0] = FRAME_MAGIC_0;
    header[1] = FRAME_MAGIC_1;
    header[2] = FRAME_VERSION;
    header[3] = FRAME_FORMAT_GRAY8;
    put_u16(&header[4], seq);
    put_u16(&header[6], width);
    put_u16(&header[8], height);
    put_u16(&header[10], frame_crc16(header, 10));
    return frame_crc16(pixels, (size_t)width * height);
}

void frame_parser_init(frame_parser_t *p, uint8_t *pixels, size_t capacity)
{
    memset(p, 0, sizeof(*p));
    p->pixels = pixels;
    p->capacity = capacity;
    p->state = ST_HEADER;
}

/*
 * Po błędnym nagłówku szuka kolejnego kandydata na początek ramki wśród
 * już odebranych bajtów, żeby nie zgubić ramki zaczynającej się w środku.
 */
static void resync_header(frame_parser_t *p)
{
    size_t next = 1;
    while (next < p->header_fill && p->header[next] != FRAME_MAGIC_0) {
        next++;
    }
    p->header_fill -= next;
    memmove(p->header, &p->header[next], p->header_fill);
}

/* Zwraca 1, gdy pełny nagłówek jest poprawny, a ramka mieści się w buforze. */
static int accept_header(frame_parser_t *p)
{
    const uint8_t *h = p->header;
    if (get_u16(&h[10]) != frame_crc16(h, 10) || h[2] != FRAME_VERSION ||
        h[3] != FRAME_FORMAT_GRAY8) {
        return 0;
    }
    uint16_t width = get_u16(&h[6]);
    uint16_t height = get_u16(&h[8]);
    size_t len = (size_t)width * height;
    if (len == 0 || len > p->capacity) {
        return 0;
    }
    p->seq = get_u16(&h[4]);
    p->width = width;
    p->height = height;
    p->payload_len = len;
    p->payload_fill = 0;
    p->crc_fill = 0;
    return 1;
}

static void feed_header(frame_parser_t *p, uint8_t byte)
{
    p->header[p->header_fill++] = byte;

    for (;;) {
        if (p->header_fill == 0) {
            return;
        }
        if (p->header[0] != FRAME_MAGIC_0 ||
            (p->header_fill >= 2 && p->header[1] != FRAME_MAGIC_1)) {
            resync_header(p);
            continue;
        }
        if (p->header_fill < FRAME_HEADER_SIZE) {
            return;
        }
        if (accept_header(p)) {
            p->header_fill = 0;
            p->state = ST_PAYLOAD;
            return;
        }
        p->header_errors++;
        resync_header(p);
    }
}

frame_parser_result_t frame_parser_feed(frame_parser_t *p, uint8_t byte)
{
    switch (p->state) {
    case ST_HEADER:
        feed_header(p, byte);
        break;
    case ST_PAYLOAD:
        p->pixels[p->payload_fill++] = byte;
        if (p->payload_fill == p->payload_len) {
            p->state = ST_CRC;
        }
        break;
    case ST_CRC:
        p->crc_bytes[p->crc_fill++] = byte;
        if (p->crc_fill == FRAME_CRC_SIZE) {
            p->state = ST_HEADER;
            if (get_u16(p->crc_bytes) == frame_crc16(p->pixels, p->payload_len)) {
                p->frames_ok++;
                return FRAME_PARSER_FRAME_READY;
            }
            p->payload_errors++;
        }
        break;
    default:
        p->state = ST_HEADER;
        p->header_fill = 0;
        break;
    }
    return FRAME_PARSER_NEED_MORE;
}
