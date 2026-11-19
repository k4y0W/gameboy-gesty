/* Sterownik ILI9341 przez SPI5: SCK D13, MOSI D11, CS D10, DC D9, RESET D8. */
#include "lcd.h"

#include "camera.h"

#include "stm32n6xx_hal.h"

#define CS_PORT GPIOA
#define CS_PIN GPIO_PIN_3
#define DC_PORT GPIOD
#define DC_PIN GPIO_PIN_7
#define RESET_PORT GPIOD
#define RESET_PIN GPIO_PIN_12

#define MAX_SCALE 4
#if CAMERA_LINK_SPI
/*
 * 200 MHz / 16 = 12,5 MHz. Przy 25 MHz ekran gubił bity, gdy zegar SCK
 * miał odgałęzienie do kamery (wspólna magistrala SPI).
 */
#define LCD_PRESCALER SPI_BAUDRATEPRESCALER_16
#define SCK_SPEED GPIO_SPEED_FREQ_MEDIUM
#else
#define LCD_PRESCALER SPI_BAUDRATEPRESCALER_8 /* 200 MHz / 8 = 25 MHz, tylko ekran na magistrali */
#define SCK_SPEED GPIO_SPEED_FREQ_VERY_HIGH
#endif
#define MAX_IMAGE_WIDTH 160

static SPI_HandleTypeDef hspi5;

static void fail(void)
{
    for (;;) {
    }
}

static void spi_init(void)
{
    RCC_PeriphCLKInitTypeDef clock = {0};
    clock.PeriphClockSelection = RCC_PERIPHCLK_SPI5;
    clock.Spi5ClockSelection = RCC_SPI5CLKSOURCE_PCLK2;
    if (HAL_RCCEx_PeriphCLKConfig(&clock) != HAL_OK) {
        fail();
    }
    __HAL_RCC_SPI5_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = SCK_SPEED;
    gpio.Alternate = GPIO_AF5_SPI5;
    gpio.Pin = GPIO_PIN_15;
    HAL_GPIO_Init(GPIOE, &gpio);
    gpio.Pin = GPIO_PIN_2;
    HAL_GPIO_Init(GPIOG, &gpio);
#if CAMERA_LINK_SPI
    /* D12 = PG1, MISO: dane z kamery. Bez podciągania, bo to pin startowy GPIO12 w ESP32. */
    gpio.Pin = GPIO_PIN_1;
    HAL_GPIO_Init(GPIOG, &gpio);
#endif

    HAL_GPIO_WritePin(CS_PORT, CS_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(RESET_PORT, RESET_PIN, GPIO_PIN_SET);
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Alternate = 0;
    gpio.Pin = CS_PIN;
    HAL_GPIO_Init(CS_PORT, &gpio);
    gpio.Pin = DC_PIN;
    HAL_GPIO_Init(DC_PORT, &gpio);
    gpio.Pin = RESET_PIN;
    HAL_GPIO_Init(RESET_PORT, &gpio);

    hspi5.Instance = SPI5;
    hspi5.Init.Mode = SPI_MODE_MASTER;
    hspi5.Init.Direction = SPI_DIRECTION_2LINES_TXONLY;
    hspi5.Init.DataSize = SPI_DATASIZE_8BIT;
    hspi5.Init.CLKPolarity = SPI_POLARITY_LOW;
    hspi5.Init.CLKPhase = SPI_PHASE_1EDGE;
    hspi5.Init.NSS = SPI_NSS_SOFT;
    hspi5.Init.BaudRatePrescaler = LCD_PRESCALER;
    hspi5.Init.FirstBit = SPI_FIRSTBIT_MSB;
    hspi5.Init.TIMode = SPI_TIMODE_DISABLE;
    hspi5.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    hspi5.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
    hspi5.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
    hspi5.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_ENABLE;
    if (HAL_SPI_Init(&hspi5) != HAL_OK) {
        fail();
    }
}

/* --- Diagnostyka: sterowanie pinami bezpośrednio, z pominięciem modułu SPI. --- */

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
} bb_pin_t;

static const bb_pin_t PIN_CS = {GPIOA, GPIO_PIN_3};     /* D10 */
static const bb_pin_t PIN_RESET = {GPIOD, GPIO_PIN_12}; /* D8 */
static const bb_pin_t PIN_DC = {GPIOD, GPIO_PIN_7};     /* D9 */
static const bb_pin_t PIN_MOSI = {GPIOG, GPIO_PIN_2};   /* D11 */
static const bb_pin_t PIN_SCK = {GPIOE, GPIO_PIN_15};   /* D13 */

static bb_pin_t bb_cs, bb_reset, bb_dc, bb_mosi, bb_sck;

static void bb_write(bb_pin_t pin, int high)
{
    HAL_GPIO_WritePin(pin.port, pin.pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void bb_delay(void)
{
    for (volatile int i = 0; i < 40; i++) {
    }
}

static void bb_byte(uint8_t value)
{
    for (int bit = 7; bit >= 0; bit--) {
        bb_write(bb_mosi, (value >> bit) & 1u);
        bb_delay();
        bb_write(bb_sck, 1);
        bb_delay();
        bb_write(bb_sck, 0);
        bb_delay();
    }
}

static void bb_command(uint8_t cmd, const uint8_t *args, unsigned len)
{
    bb_write(bb_cs, 0);
    bb_write(bb_dc, 0);
    bb_byte(cmd);
    bb_write(bb_dc, 1);
    for (unsigned i = 0; i < len; i++) {
        bb_byte(args[i]);
    }
    bb_write(bb_cs, 1);
}

/* Zwraca 1, gdy pin po ustawieniu faktycznie odczytuje stan wysoki i niski. */
static int pin_follows(bb_pin_t pin)
{
    bb_write(pin, 1);
    HAL_Delay(2);
    int high = HAL_GPIO_ReadPin(pin.port, pin.pin) == GPIO_PIN_SET;
    bb_write(pin, 0);
    HAL_Delay(2);
    int low = HAL_GPIO_ReadPin(pin.port, pin.pin) == GPIO_PIN_RESET;
    return high && low;
}

void lcd_diagnostic(int results[5])
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    const bb_pin_t pins[5] = {PIN_CS, PIN_RESET, PIN_DC, PIN_MOSI, PIN_SCK};
    GPIO_InitTypeDef gpio = {0};
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    for (int i = 0; i < 5; i++) {
        gpio.Pin = pins[i].pin;
        HAL_GPIO_Init(pins[i].port, &gpio);
    }
    for (int i = 0; i < 5; i++) {
        results[i] = pin_follows(pins[i]);
    }
}

const lcd_scan_info_t *lcd_scan_info(int index)
{
    /* Kolory dobrane tak, by odczyt nie zależał od kolejności RGB/BGR panelu. */
    static const lcd_scan_info_t info[LCD_SCAN_COUNT] = {
        {"poprawne polaczenie", "fioletowy"},
        {"zamienione DC i RESET", "zielony"},
        {"zamienione SDI i SCK", "czarny"},
        {"DC-RESET i SDI-SCK", "szary"},
        {"zamienione CS i DC", "zolty lub turkusowy"},
        {"zamienione CS i RESET", "czerwony lub niebieski"},
    };
    return &info[index];
}

void lcd_scan_step(int index)
{
    static const uint16_t colors[LCD_SCAN_COUNT] = {0xF81F, 0x07E0, 0x0000, 0x8410, 0xFFE0, 0xF800};
    bb_cs = PIN_CS;
    bb_reset = PIN_RESET;
    bb_dc = PIN_DC;
    bb_mosi = PIN_MOSI;
    bb_sck = PIN_SCK;
    switch (index) {
    case 1: bb_dc = PIN_RESET; bb_reset = PIN_DC; break;
    case 2: bb_mosi = PIN_SCK; bb_sck = PIN_MOSI; break;
    case 3: bb_dc = PIN_RESET; bb_reset = PIN_DC; bb_mosi = PIN_SCK; bb_sck = PIN_MOSI; break;
    case 4: bb_cs = PIN_DC; bb_dc = PIN_CS; break;
    case 5: bb_cs = PIN_RESET; bb_reset = PIN_CS; break;
    default: break;
    }

    bb_write(bb_sck, 0);
    bb_write(bb_cs, 1);
    bb_write(bb_reset, 0);
    HAL_Delay(20);
    bb_write(bb_reset, 1);
    HAL_Delay(150);

    bb_command(0x01, NULL, 0);
    HAL_Delay(150);
    bb_command(0x11, NULL, 0);
    HAL_Delay(120);
    const uint8_t pixel_format = 0x55;
    const uint8_t orientation = 0x28;
    bb_command(0x3A, &pixel_format, 1);
    bb_command(0x36, &orientation, 1);
    bb_command(0x29, NULL, 0);
    HAL_Delay(20);

    const uint8_t columns[4] = {0, 0, (uint8_t)((LCD_WIDTH - 1) >> 8), (uint8_t)(LCD_WIDTH - 1)};
    const uint8_t rows[4] = {0, 0, (uint8_t)((LCD_HEIGHT - 1) >> 8), (uint8_t)(LCD_HEIGHT - 1)};
    bb_command(0x2A, columns, 4);
    bb_command(0x2B, rows, 4);

    bb_command(0x2C, NULL, 0);
    bb_write(bb_cs, 0);
    bb_write(bb_dc, 1);
    uint16_t color = colors[index];
    for (uint32_t i = 0; i < (uint32_t)LCD_WIDTH * LCD_HEIGHT; i++) {
        bb_byte((uint8_t)(color >> 8));
        bb_byte((uint8_t)color);
    }
    bb_write(bb_cs, 1);
}

/* Ekran: tylko nadawanie, 25 MHz, tryb 0. Kamera (ESP32 slave): odbiór, 6,25 MHz, tryb 3. */
static void spi_configure(int camera)
{
    hspi5.Init.Direction = camera ? SPI_DIRECTION_2LINES : SPI_DIRECTION_2LINES_TXONLY;
    hspi5.Init.BaudRatePrescaler = camera ? SPI_BAUDRATEPRESCALER_32 : LCD_PRESCALER;
    hspi5.Init.CLKPolarity = camera ? SPI_POLARITY_HIGH : SPI_POLARITY_LOW;
    hspi5.Init.CLKPhase = camera ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
    if (HAL_SPI_Init(&hspi5) != HAL_OK) {
        fail();
    }
}

int lcd_bus_read(GPIO_TypeDef *cs_port, uint16_t cs_pin, uint8_t *data, uint16_t len)
{
    spi_configure(1);
    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_RESET);
    /* Pełny dupleks: wysyłamy cokolwiek (ekran ma CS wysoko i to ignoruje), odbieramy kamerę. */
    HAL_StatusTypeDef status = HAL_SPI_TransmitReceive(&hspi5, data, data, len, 100);
    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);
    spi_configure(0);
    return status == HAL_OK;
}

static void spi_write(const uint8_t *data, uint16_t len)
{
    if (HAL_SPI_Transmit(&hspi5, data, len, 1000) != HAL_OK) {
        fail();
    }
}

static void command(uint8_t cmd, const uint8_t *args, uint16_t len)
{
    HAL_GPIO_WritePin(CS_PORT, CS_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(DC_PORT, DC_PIN, GPIO_PIN_RESET);
    spi_write(&cmd, 1);
    if (len > 0) {
        HAL_GPIO_WritePin(DC_PORT, DC_PIN, GPIO_PIN_SET);
        spi_write(args, len);
    }
    HAL_GPIO_WritePin(CS_PORT, CS_PIN, GPIO_PIN_SET);
}

/* Po wywołaniu CS zostaje aktywny, a kolejne bajty to piksele. */
static void begin_pixels(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint16_t x2 = (uint16_t)(x + w - 1);
    uint16_t y2 = (uint16_t)(y + h - 1);
    const uint8_t columns[4] = {(uint8_t)(x >> 8), (uint8_t)x, (uint8_t)(x2 >> 8), (uint8_t)x2};
    const uint8_t rows[4] = {(uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(y2 >> 8), (uint8_t)y2};
    command(0x2A, columns, 4);
    command(0x2B, rows, 4);

    const uint8_t write_memory = 0x2C;
    HAL_GPIO_WritePin(CS_PORT, CS_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(DC_PORT, DC_PIN, GPIO_PIN_RESET);
    spi_write(&write_memory, 1);
    HAL_GPIO_WritePin(DC_PORT, DC_PIN, GPIO_PIN_SET);
}

static void end_pixels(void)
{
    HAL_GPIO_WritePin(CS_PORT, CS_PIN, GPIO_PIN_SET);
}

void lcd_init(void)
{
    spi_init();

    HAL_GPIO_WritePin(RESET_PORT, RESET_PIN, GPIO_PIN_RESET);
    HAL_Delay(20);
    HAL_GPIO_WritePin(RESET_PORT, RESET_PIN, GPIO_PIN_SET);
    HAL_Delay(150);

    command(0x01, NULL, 0); /* reset programowy */
    HAL_Delay(150);
    command(0x11, NULL, 0); /* wyjście z uśpienia */
    HAL_Delay(120);

    const uint8_t pixel_format = 0x55; /* RGB565 */
    const uint8_t orientation = 0x28;  /* poziomo, kolejność BGR */
    command(0x3A, &pixel_format, 1);
    command(0x36, &orientation, 1);
    command(0x29, NULL, 0); /* włączenie wyświetlania */
    HAL_Delay(20);
}

void lcd_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    static uint8_t line[LCD_WIDTH * 2];
    if (w == 0 || h == 0 || w > LCD_WIDTH) {
        return;
    }
    for (uint16_t i = 0; i < w; i++) {
        line[2 * i] = (uint8_t)(color >> 8);
        line[2 * i + 1] = (uint8_t)color;
    }
    begin_pixels(x, y, w, h);
    for (uint16_t row = 0; row < h; row++) {
        spi_write(line, (uint16_t)(w * 2));
    }
    end_pixels();
}

void lcd_draw_gray(uint16_t x, uint16_t y, const uint8_t *pixels, uint16_t w, uint16_t h, uint8_t scale)
{
    static uint8_t line[MAX_IMAGE_WIDTH * MAX_SCALE * 2];
    if (scale == 0 || scale > MAX_SCALE || w > MAX_IMAGE_WIDTH) {
        return;
    }
    uint16_t out_width = (uint16_t)(w * scale);
    begin_pixels(x, y, out_width, (uint16_t)(h * scale));
    for (uint16_t row = 0; row < h; row++) {
        const uint8_t *src = &pixels[(uint32_t)row * w];
        uint8_t *dst = line;
        for (uint16_t col = 0; col < w; col++) {
            uint8_t g = src[col];
            uint16_t color = (uint16_t)(((g & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (g >> 3));
            for (uint8_t s = 0; s < scale; s++) {
                *dst++ = (uint8_t)(color >> 8);
                *dst++ = (uint8_t)color;
            }
        }
        for (uint8_t s = 0; s < scale; s++) {
            spi_write(line, (uint16_t)(out_width * 2));
        }
    }
    end_pixels();
}

/* Czcionka 5x7, jeden bajt na kolumnę. */
static const uint8_t *glyph(char c)
{
    static const uint8_t digits[10][5] = {
        {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00},
        {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31},
        {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
        {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
        {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E},
    };
    static const struct {
        char c;
        uint8_t columns[5];
    } letters[] = {
        {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
        {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}}, {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
        {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}}, {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
        {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}}, {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}},
        {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'%', {0x23, 0x13, 0x08, 0x64, 0x62}},
        {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}}, {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
        {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}}, {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}},
        {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}}, {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
        {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}}, {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
        {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}}, {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
        {'S', {0x46, 0x49, 0x49, 0x49, 0x31}}, {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
        {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}}, {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
        {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}}, {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
        {'X', {0x63, 0x14, 0x08, 0x14, 0x63}}, {'>', {0x00, 0x41, 0x22, 0x14, 0x08}},
        {'<', {0x08, 0x14, 0x22, 0x41, 0x00}}, {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
        {'-', {0x08, 0x08, 0x08, 0x08, 0x08}}, {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}},
        {'.', {0x00, 0x60, 0x60, 0x00, 0x00}}, {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
    };
    static const uint8_t blank[5] = {0};

    if (c >= '0' && c <= '9') {
        return digits[c - '0'];
    }
    for (unsigned i = 0; i < sizeof(letters) / sizeof(letters[0]); i++) {
        if (letters[i].c == c) {
            return letters[i].columns;
        }
    }
    return blank;
}

void lcd_draw_text_scaled(uint16_t x, uint16_t y, const char *text, uint16_t color, uint16_t background,
                          uint8_t scale)
{
    enum { MAX_TEXT_SCALE = 4 };
    static uint8_t cell[6 * MAX_TEXT_SCALE * 7 * MAX_TEXT_SCALE * 2];
    if (scale == 0 || scale > MAX_TEXT_SCALE) {
        return;
    }
    const uint16_t cell_w = (uint16_t)(6 * scale);
    const uint16_t cell_h = (uint16_t)(7 * scale);

    for (; *text != '\0' && x + cell_w <= LCD_WIDTH; text++, x = (uint16_t)(x + cell_w)) {
        const uint8_t *columns = glyph(*text);
        uint8_t *dst = cell;
        for (int row = 0; row < cell_h; row++) {
            for (int col = 0; col < cell_w; col++) {
                int source_col = col / scale;
                int on = source_col < 5 && ((columns[source_col] >> (row / scale)) & 1u);
                uint16_t pixel = on ? color : background;
                *dst++ = (uint8_t)(pixel >> 8);
                *dst++ = (uint8_t)pixel;
            }
        }
        begin_pixels(x, y, cell_w, cell_h);
        spi_write(cell, (uint16_t)(cell_w * cell_h * 2));
        end_pixels();
    }
}

void lcd_draw_text(uint16_t x, uint16_t y, const char *text, uint16_t color, uint16_t background)
{
    lcd_draw_text_scaled(x, y, text, color, background, 2);
}

void lcd_draw_raw(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t *pixels)
{
    if (w == 0 || h == 0 || x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
        return;
    }
    begin_pixels(x, y, w, h);
    uint32_t total = (uint32_t)w * h * 2u;
    for (uint32_t done = 0; done < total;) {
        uint32_t chunk = total - done > 60000u ? 60000u : total - done;
        spi_write(&pixels[done], (uint16_t)chunk);
        done += chunk;
    }
    end_pixels();
}
