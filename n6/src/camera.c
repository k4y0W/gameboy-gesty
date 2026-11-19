#include "camera.h"

#include <string.h>

#include "frame_protocol.h"
#include "lcd.h"
#include "stm32n6xx_hal.h"

#define PIXELS (CAMERA_SIZE * CAMERA_SIZE)

static camera_stats_t stats;
static uint8_t frame[PIXELS];

#if !CAMERA_LINK_SPI
/* ------------------------------------------------------------- UART */

#define RING_SIZE 32768u /* potęga dwójki: mieści kilka klatek na czas rysowania */

static UART_HandleTypeDef huart3;
static uint8_t ring[RING_SIZE];
static volatile uint32_t ring_head;
static uint32_t ring_tail;
static volatile uint32_t overflows;
static frame_parser_t parser;

void USART3_IRQHandler(void)
{
    uint32_t isr = USART3->ISR;
    if (isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) {
        USART3->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
    }
    if (isr & USART_ISR_RXNE_RXFNE) {
        uint8_t byte = (uint8_t)USART3->RDR;
        uint32_t head = ring_head;
        uint32_t next = (head + 1u) & (RING_SIZE - 1u);
        if (next == ring_tail) {
            overflows++;
        } else {
            ring[head] = byte;
            ring_head = next;
        }
    }
}

void camera_init(void)
{
    RCC_PeriphCLKInitTypeDef clock = {0};
    clock.PeriphClockSelection = RCC_PERIPHCLK_USART3;
    clock.Usart3ClockSelection = RCC_USART3CLKSOURCE_PCLK1;
    HAL_RCCEx_PeriphCLKConfig(&clock);
    __HAL_RCC_USART3_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_9; /* D0 */
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP; /* odłączony przewód nie generuje śmieci */
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOD, &gpio);

    huart3.Instance = USART3;
    huart3.Init.BaudRate = 2000000;
    huart3.Init.WordLength = UART_WORDLENGTH_8B;
    huart3.Init.StopBits = UART_STOPBITS_1;
    huart3.Init.Parity = UART_PARITY_NONE;
    huart3.Init.Mode = UART_MODE_RX;
    huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart3.Init.OverSampling = UART_OVERSAMPLING_16;
    huart3.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart3.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    huart3.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    HAL_UART_Init(&huart3);

    frame_parser_init(&parser, frame, PIXELS);
    __HAL_UART_ENABLE_IT(&huart3, UART_IT_RXNE);
    HAL_NVIC_SetPriority(USART3_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
}

int camera_poll(uint32_t now, int want, uint8_t pixels[PIXELS])
{
    (void)now;
    while (ring_tail != ring_head) {
        uint8_t byte = ring[ring_tail];
        ring_tail = (ring_tail + 1u) & (RING_SIZE - 1u);
        if (frame_parser_feed(&parser, byte) != FRAME_PARSER_FRAME_READY) {
            continue;
        }
        if (parser.width != CAMERA_SIZE || parser.height != CAMERA_SIZE) {
            continue;
        }
        stats.frames++;
        stats.last_seq = parser.seq;
        if (want) {
            memcpy(pixels, frame, PIXELS);
            return 1; /* jedna klatka na obieg pętli, żeby gra miała czas */
        }
    }
    return 0;
}

camera_stats_t camera_stats(void)
{
    stats.bad = parser.header_errors + parser.payload_errors;
    stats.overflows = overflows;
    return stats;
}

#else
/* -------------------------------------------------------------- SPI */

#define CS_PORT GPIOD
#define CS_PIN GPIO_PIN_9 /* D0 */
#define PERIOD_MS 50u     /* kamera daje ok. 19 kl./s, częściej nie ma po co pytać */
/* Tyle samo co po stronie ESP32: ramka dopełniona do wielokrotności 4 bajtów. */
#define WIRE_SIZE ((FRAME_HEADER_SIZE + PIXELS + FRAME_CRC_SIZE + 3u) & ~3u)

static uint8_t wire[WIRE_SIZE];
static uint32_t last_read;

void camera_init(void)
{
    __HAL_RCC_GPIOD_CLK_ENABLE();
    HAL_GPIO_WritePin(CS_PORT, CS_PIN, GPIO_PIN_SET);
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = CS_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(CS_PORT, &gpio);
}

int camera_poll(uint32_t now, int want, uint8_t pixels[PIXELS])
{
    if (!want || now - last_read < PERIOD_MS) {
        return 0;
    }
    last_read = now;
    if (!lcd_bus_read(CS_PORT, CS_PIN, wire, WIRE_SIZE)) {
        stats.bad++;
        return 0;
    }
    frame_parser_t parser;
    frame_parser_init(&parser, frame, PIXELS);
    for (uint32_t i = 0; i < WIRE_SIZE; i++) {
        if (frame_parser_feed(&parser, wire[i]) == FRAME_PARSER_FRAME_READY &&
            parser.width == CAMERA_SIZE && parser.height == CAMERA_SIZE) {
            stats.frames++;
            stats.last_seq = parser.seq;
            memcpy(pixels, frame, PIXELS);
            return 1;
        }
    }
    stats.bad++;
    return 0;
}

camera_stats_t camera_stats(void)
{
    return stats;
}
#endif
