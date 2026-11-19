#ifndef LCD_H
#define LCD_H

#include <stdint.h>

#define LCD_WIDTH 320
#define LCD_HEIGHT 240

#define LCD_BLACK 0x0000u
#define LCD_WHITE 0xFFFFu
#define LCD_RED 0xF800u
#define LCD_GREEN 0x07E0u
#define LCD_BLUE 0x001Fu
#define LCD_YELLOW 0xFFE0u
#define LCD_GRAY 0x8410u
#define LCD_DARK 0x2104u

#define LCD_SCAN_COUNT 6

typedef struct {
    const char *wiring;
    const char *color;
} lcd_scan_info_t;

/* Sprawdza, czy STM32 steruje pinami CS, RESET, DC, MOSI i SCK. */
void lcd_diagnostic(int results[5]);

/* Próbuje jeden wariant połączeń bez modułu SPI i maluje ekran kolorem tego wariantu. */
void lcd_scan_step(int index);
const lcd_scan_info_t *lcd_scan_info(int index);

void lcd_init(void);
void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);

/* Rysuje obraz w skali szarości, powiększony całkowitą liczbą razy. */
void lcd_draw_gray(uint16_t x, uint16_t y, const uint8_t *pixels, uint16_t w, uint16_t h, uint8_t scale);

/* Tekst czcionką 5x7 powiększoną 2 razy (znak 12x14 px). Bez polskich liter i małych liter. */
void lcd_draw_text(uint16_t x, uint16_t y, const char *text, uint16_t color, uint16_t background);

/* To samo w dowolnym powiększeniu 1..4 (znak 6*scale x 7*scale px). */
void lcd_draw_text_scaled(uint16_t x, uint16_t y, const char *text, uint16_t color, uint16_t background,
                          uint8_t scale);

/* Prostokąt gotowych pikseli RGB565, starszy bajt pierwszy. Jedno okno = brak migotania. */
void lcd_draw_raw(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t *pixels);

#endif
