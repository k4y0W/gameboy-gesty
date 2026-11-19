/*
 * Snake sterowany dłonią: ESP32-CAM -> USART3 (D0) -> parser ramek -> detektor dłoni
 * (sieć int8 na Cortex-M55) -> strefa kadru = kierunek, pięść = start/pauza -> ILI9341.
 * Co sekundę wysyła statystyki przez USB ST-LINK (USART1, 2 Mbaud, tools/keys.py).
 */
#include <stdio.h>

#include "frame_protocol.h"
#include "gesture.h"
#include "gesture_net.h"
#include "hand.h"
#include "game_screen.h"
#include "snake.h"
#include "lcd.h"
#include "stm32n6xx_hal.h"

#define IMAGE_SIZE 96
#define RING_SIZE 32768u /* potęga dwójki: starczy na czas rysowania kilku klatek */
#define NO_SIGNAL_MS 1000u

static UART_HandleTypeDef huart1;
static UART_HandleTypeDef huart3;

static uint8_t ring[RING_SIZE];
static volatile uint32_t ring_head;
static uint32_t ring_tail;
static volatile uint32_t rx_bytes;
static volatile uint32_t ring_overflows;
static volatile uint32_t uart_errors;

static uint8_t frame_pixels[IMAGE_SIZE * IMAGE_SIZE];

void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
    }
}

/* Konfiguracja zegarów z szablonu ST dla tej płytki: CPU 600 MHz, PCLK 200 MHz. */
static void system_clock_config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    if (HAL_PWREx_ConfigSupply(PWR_EXTERNAL_SOURCE_SUPPLY) != HAL_OK) {
        Error_Handler();
    }
    if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK) {
        Error_Handler();
    }

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState = RCC_HSI_ON;
    osc.HSIDiv = RCC_HSI_DIV1;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    osc.PLL1.PLLState = RCC_PLL_NONE;
    osc.PLL2.PLLState = RCC_PLL_NONE;
    osc.PLL3.PLLState = RCC_PLL_NONE;
    osc.PLL4.PLLState = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    HAL_RCC_GetClockConfig(&clk);
    if (clk.CPUCLKSource == RCC_CPUCLKSOURCE_IC1 || clk.SYSCLKSource == RCC_SYSCLKSOURCE_IC2_IC6_IC11) {
        clk.ClockType = RCC_CLOCKTYPE_CPUCLK | RCC_CLOCKTYPE_SYSCLK;
        clk.CPUCLKSource = RCC_CPUCLKSOURCE_HSI;
        clk.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
        if (HAL_RCC_ClockConfig(&clk) != HAL_OK) {
            Error_Handler();
        }
    }

    osc.OscillatorType = RCC_OSCILLATORTYPE_NONE;
    osc.PLL1.PLLState = RCC_PLL_ON;
    osc.PLL1.PLLSource = RCC_PLLSOURCE_HSI;
    osc.PLL1.PLLM = 4;
    osc.PLL1.PLLN = 75;
    osc.PLL1.PLLFractional = 0;
    osc.PLL1.PLLP1 = 1;
    osc.PLL1.PLLP2 = 1;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    clk.ClockType = RCC_CLOCKTYPE_CPUCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                    RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_PCLK5 | RCC_CLOCKTYPE_PCLK4;
    clk.CPUCLKSource = RCC_CPUCLKSOURCE_IC1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_IC2_IC6_IC11;
    clk.AHBCLKDivider = RCC_HCLK_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV1;
    clk.APB2CLKDivider = RCC_APB2_DIV1;
    clk.APB4CLKDivider = RCC_APB4_DIV1;
    clk.APB5CLKDivider = RCC_APB5_DIV1;
    clk.IC1Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
    clk.IC1Selection.ClockDivider = 2;
    clk.IC2Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
    clk.IC2Selection.ClockDivider = 3;
    clk.IC6Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
    clk.IC6Selection.ClockDivider = 4;
    clk.IC11Selection.ClockSelection = RCC_ICCLKSOURCE_PLL1;
    clk.IC11Selection.ClockDivider = 3;
    if (HAL_RCC_ClockConfig(&clk) != HAL_OK) {
        Error_Handler();
    }
}

static void uart_pins(GPIO_TypeDef *port, uint32_t pins, uint8_t alternate)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = pins;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLUP; /* odłączony przewód nie generuje wtedy śmieci */
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = alternate;
    HAL_GPIO_Init(port, &gpio);
}

static void uart_config(UART_HandleTypeDef *h, USART_TypeDef *instance, uint32_t baud, uint32_t mode)
{
    h->Instance = instance;
    h->Init.BaudRate = baud;
    h->Init.WordLength = UART_WORDLENGTH_8B;
    h->Init.StopBits = UART_STOPBITS_1;
    h->Init.Parity = UART_PARITY_NONE;
    h->Init.Mode = mode;
    h->Init.HwFlowCtl = UART_HWCONTROL_NONE;
    h->Init.OverSampling = UART_OVERSAMPLING_16;
    h->Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    h->Init.ClockPrescaler = UART_PRESCALER_DIV1;
    h->AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    if (HAL_UART_Init(h) != HAL_OK) {
        Error_Handler();
    }
}

static void uarts_init(void)
{
    RCC_PeriphCLKInitTypeDef clock = {0};
    clock.PeriphClockSelection = RCC_PERIPHCLK_USART1 | RCC_PERIPHCLK_USART3;
    clock.Usart1ClockSelection = RCC_USART1CLKSOURCE_PCLK2;
    clock.Usart3ClockSelection = RCC_USART3CLKSOURCE_PCLK1;
    if (HAL_RCCEx_PeriphCLKConfig(&clock) != HAL_OK) {
        Error_Handler();
    }

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    uart_pins(GPIOE, GPIO_PIN_5 | GPIO_PIN_6, GPIO_AF7_USART1);
    uart_pins(GPIOD, GPIO_PIN_9, GPIO_AF7_USART3);

    /* 2 Mbaud: przez ten port idą też klatki do Maca (tools/live.py --baud 2000000). */
    uart_config(&huart1, USART1, 2000000, UART_MODE_TX_RX);
    uart_config(&huart3, USART3, 2000000, UART_MODE_RX);

    __HAL_UART_ENABLE_IT(&huart3, UART_IT_RXNE);
    HAL_NVIC_SetPriority(USART3_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
}

void USART3_IRQHandler(void)
{
    uint32_t isr = USART3->ISR;
    if (isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) {
        USART3->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
        uart_errors++;
    }
    if (isr & USART_ISR_RXNE_RXFNE) {
        uint8_t byte = (uint8_t)USART3->RDR;
        uint32_t head = ring_head;
        uint32_t next = (head + 1u) & (RING_SIZE - 1u);
        if (next == ring_tail) {
            ring_overflows++;
        } else {
            ring[head] = byte;
            ring_head = next;
        }
        rx_bytes++;
    }
}

/* Raport błędu procesora na porcie ST-LINK: przyczyna (CFSR, HFSR) i adres instrukcji. */
void fault_report(const uint32_t *frame)
{
    char text[128];
    int len = snprintf(text, sizeof(text),
                       "\r\nBLAD PROCESORA: CFSR=%08lx HFSR=%08lx BFAR=%08lx MMFAR=%08lx PC=%08lx LR=%08lx\r\n",
                       (unsigned long)SCB->CFSR, (unsigned long)SCB->HFSR, (unsigned long)SCB->BFAR,
                       (unsigned long)SCB->MMFAR, (unsigned long)frame[6], (unsigned long)frame[5]);
    for (;;) {
        HAL_UART_Transmit(&huart1, (const uint8_t *)text, (uint16_t)len, 100);
        for (volatile uint32_t i = 0; i < 50000000u; i++) {
        }
    }
}

__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile("tst lr, #4\n"
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "b fault_report\n");
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

static void log_text(const char *text, int len)
{
    if (len > 0) {
        HAL_UART_Transmit(&huart1, (const uint8_t *)text, (uint16_t)len, 100);
    }
}

#ifdef FORWARD_TO_MAC
/* Wysyła klatkę tym samym protokołem co kamera; logi tekstowe parser po stronie Maca pomija. */
static void forward_frame(const frame_parser_t *p)
{
    uint8_t header[FRAME_HEADER_SIZE];
    uint16_t crc = frame_encode_header(header, p->seq, p->width, p->height, p->pixels);
    const uint8_t crc_bytes[FRAME_CRC_SIZE] = {(uint8_t)(crc & 0xFFu), (uint8_t)(crc >> 8)};
    HAL_UART_Transmit(&huart1, header, sizeof(header), 100);
    HAL_UART_Transmit(&huart1, p->pixels, (uint16_t)p->payload_len, 200);
    HAL_UART_Transmit(&huart1, crc_bytes, sizeof(crc_bytes), 100);
}
#endif

/* Napisy bez polskich znaków, bo czcionka ich nie ma. */
static const char *const GESTURE_LABELS[GESTURE_COUNT] = {"SRODEK", "GORA", "DOL", "LEWO", "PRAWO", "PIESC"};

#define GAME_TICK_MS 500u
#define HAND_THRESHOLD 0.5f /* od jakiej pewności pole siatki uznajemy za dłoń */
#define DEAD_ZONE 0.15f     /* połowa boku środkowego kwadratu, w którym wąż jedzie prosto */
#define STABLE_FRAMES 2     /* tyle klatek z rzędu ta sama strefa, zanim wąż skręci */

/*
 * Kamera daje obraz do góry nogami, więc domyślnie obracamy go o 180 stopni:
 * wtedy można trzymać ją normalnie, a sieć widzi dłonie palcami do góry, jak w treningu.
 * Klawisz R przełącza obrót, M odbicie lewo-prawo (tools/keys.py).
 */
static int rotate_180 = 1;
static int mirror_view = 0;

/* Obrót o 180 stopni to po prostu odwrócenie kolejności pikseli. */
static void rotate_frame_180(uint8_t *pixels, int count)
{
    for (int i = 0, j = count - 1; i < j; i++, j--) {
        uint8_t t = pixels[i];
        pixels[i] = pixels[j];
        pixels[j] = t;
    }
}

static uint32_t net_runs;
static uint32_t net_ms_total;
static hand_t last_hand;
static gesture_t last_zone = GESTURE_NONE;

static const char *zone_label(void)
{
    return last_hand.found ? GESTURE_LABELS[last_zone] : "BRAK";
}

/* Szuka dłoni na klatce. Zwraca 1 i ustawia *event, gdy filtr zatwierdził nowy kierunek lub pięść. */
static int detect_frame(gesture_filter_t *filter, gesture_t *event)
{
    uint32_t start = HAL_GetTick();
    gn_output_t out = gesture_net_run(frame_pixels);
    hand_t hand = hand_detect(out.values, out.height, out.width, out.zero_point, out.scale, HAND_THRESHOLD);
    net_ms_total += HAL_GetTick() - start;
    net_runs++;

    if (mirror_view) {
        hand.x = 1.0f - hand.x;
    }
    last_hand = hand;
    last_zone = GESTURE_NONE;
    if (hand.found) {
        last_zone = hand.fist ? GESTURE_FIST : hand_zone(hand.x, hand.y, DEAD_ZONE);
    }
    /* Próg pewności jest już w hand_detect, więc filtr sprawdza tylko stabilność. */
    return gesture_filter_update(filter, last_zone, 255, event);
}

/* Zapasowe sterowanie z klawiatury Maca przez port ST-LINK: W A S D i spacja. */
static int read_key_gesture(gesture_t *event)
{
    if (USART1->ISR & USART_ISR_ORE) {
        USART1->ICR = USART_ICR_ORECF;
    }
    if (!(USART1->ISR & USART_ISR_RXNE_RXFNE)) {
        return 0;
    }
    switch ((char)USART1->RDR) {
    case 'w': case 'W': *event = GESTURE_UP; return 1;
    case 's': case 'S': *event = GESTURE_DOWN; return 1;
    case 'a': case 'A': *event = GESTURE_LEFT; return 1;
    case 'd': case 'D': *event = GESTURE_RIGHT; return 1;
    case ' ': *event = GESTURE_FIST; return 1;
    case 'm': case 'M':
        mirror_view = !mirror_view;
        return 0;
    case 'r': case 'R':
        rotate_180 = !rotate_180;
        return 0;
    default: return 0;
    }
}

/* Pasy kolorów sprawdzają ekran i kolejność barw jeszcze przed grą. */
static void show_color_test(void)
{
    lcd_fill_rect(0, 0, LCD_WIDTH, 80, LCD_RED);
    lcd_fill_rect(0, 80, LCD_WIDTH, 80, LCD_GREEN);
    lcd_fill_rect(0, 160, LCD_WIDTH, 80, LCD_BLUE);
    HAL_Delay(800);
    lcd_fill_rect(0, 0, LCD_WIDTH, LCD_HEIGHT, LCD_BLACK);
}

int main(void)
{
    SCB_EnableICache();
    SCB_EnableDCache();
    HAL_Init();
    system_clock_config();
    uarts_init();

    char text[160];
    log_text(text, snprintf(text, sizeof(text), "\r\nStart gry\r\n"));

    int pins[5];
    lcd_diagnostic(pins);
#ifdef LCD_WIRING_SCAN /* make EXTRA_CFLAGS=-DLCD_WIRING_SCAN: test zamienionych przewodów ekranu */
    for (int i = 0; i < LCD_SCAN_COUNT; i++) {
        const lcd_scan_info_t *info = lcd_scan_info(i);
        log_text(text, snprintf(text, sizeof(text), "test %d: %s, kolor %s\r\n", i + 1, info->wiring, info->color));
        lcd_scan_step(i);
        HAL_Delay(1000);
    }
#endif
    lcd_init();
    show_color_test();

    frame_parser_t parser;
    frame_parser_init(&parser, frame_pixels, sizeof(frame_pixels));
    gesture_filter_t filter;
    gesture_filter_init(&filter, 1, STABLE_FRAMES);

    /* Próba sieci na czarnym obrazie: rozmiar siatki i czas, zanim ruszy gra. */
    {
        static const uint8_t black[GN_INPUT_SIZE * GN_INPUT_SIZE];
        uint32_t start = HAL_GetTick();
        gn_output_t out = gesture_net_run(black);
        hand_t hand = hand_detect(out.values, out.height, out.width, out.zero_point, out.scale, HAND_THRESHOLD);
        log_text(text, snprintf(text, sizeof(text), "siatka %dx%dx%d, czarny obraz: dlon %d%%, %lums\r\n",
                                out.height, out.width, out.channels, (int)(hand.score * 100.0f),
                                (unsigned long)(HAL_GetTick() - start)));
        if (out.channels != 3) {
            log_text(text, snprintf(text, sizeof(text), "ZLY MODEL: oczekiwano 3 klas na pole\r\n"));
        }
    }

    static snake_t game;
    snake_init(&game, HAL_GetTick() * 2654435761u + 1u, true);
    game_screen_full(&game);
    game_screen_status(&game);

    uint32_t last_report = HAL_GetTick();
    uint32_t last_tick = HAL_GetTick();
    uint32_t last_frame = 0;
    uint32_t frames_in_second = 0;
    snake_state_t shown_state = game.state;
    const char *shown_label = NULL;
    int shown_percent = -100;
    int shown_mirror = mirror_view;
    int shown_rotate = rotate_180;

    for (;;) {
        gesture_t event;
        int have_event = read_key_gesture(&event);

        while (!have_event && ring_tail != ring_head) {
            uint8_t byte = ring[ring_tail];
            ring_tail = (ring_tail + 1u) & (RING_SIZE - 1u);
            if (frame_parser_feed(&parser, byte) == FRAME_PARSER_FRAME_READY) {
                frames_in_second++;
                last_frame = HAL_GetTick();
                if (parser.width != IMAGE_SIZE || parser.height != IMAGE_SIZE) {
                    break;
                }
                if (rotate_180) {
                    rotate_frame_180(frame_pixels, IMAGE_SIZE * IMAGE_SIZE);
                }
                /* Gdy w buforze czeka już kolejna klatka, sieć ją pominie, żeby nie gubić danych. */
                uint32_t backlog = (ring_head - ring_tail) & (RING_SIZE - 1u);
                if (backlog < FRAME_HEADER_SIZE + GN_INPUT_SIZE * GN_INPUT_SIZE) {
                    have_event = detect_frame(&filter, &event);
                }
                game_screen_preview(frame_pixels, mirror_view, &last_hand, DEAD_ZONE);
                break; /* po każdej klatce wróć do pętli, żeby gra też miała czas */
            }
        }

        if (have_event) {
            log_text(text, snprintf(text, sizeof(text), "GEST: %s\r\n", GESTURE_LABELS[event]));
            snake_handle_gesture(&game, event);
        }

        uint32_t now = HAL_GetTick();
        if (now - last_tick >= GAME_TICK_MS) {
            last_tick = now;
            snake_changes_t changes = snake_step(&game);
            game_screen_changes(&game, &changes);
            if (changes.ate) {
                game_screen_status(&game);
            }
        }
        if (game.state != shown_state) {
            shown_state = game.state;
            game_screen_full(&game);
            game_screen_status(&game);
            shown_label = NULL; /* panel został wyczyszczony, napisz strefę od nowa */
        }
        int percent = (int)(last_hand.score * 100.0f + 0.5f);
        if (zone_label() != shown_label || percent / 5 != shown_percent / 5) {
            shown_label = zone_label();
            shown_percent = percent;
            game_screen_gesture(shown_label, percent);
        }
        if (mirror_view != shown_mirror) {
            shown_mirror = mirror_view;
            log_text(text, snprintf(text, sizeof(text), "LUSTRO: %s\r\n", mirror_view ? "tak" : "nie"));
        }
        if (rotate_180 != shown_rotate) {
            shown_rotate = rotate_180;
            log_text(text, snprintf(text, sizeof(text), "OBROT 180: %s\r\n", rotate_180 ? "tak" : "nie"));
        }

        if (now - last_report >= 1000u) {
            int camera_ok = now - last_frame <= NO_SIGNAL_MS;
            log_text(text, snprintf(text, sizeof(text),
                                    "kamera=%s fps=%lu dlon=%s x=%d%% y=%d%% pewnosc=%d%% czas=%lums wynik=%u "
                                    "bledy=%lu przepelnienia=%lu\r\n",
                                    camera_ok ? "ok" : "BRAK", (unsigned long)frames_in_second, zone_label(),
                                    (int)(last_hand.x * 100.0f), (int)(last_hand.y * 100.0f),
                                    (int)(last_hand.score * 100.0f),
                                    (unsigned long)(net_runs ? net_ms_total / net_runs : 0), (unsigned)game.score,
                                    (unsigned long)(parser.header_errors + parser.payload_errors),
                                    (unsigned long)ring_overflows));
            net_runs = 0;
            net_ms_total = 0;
            frames_in_second = 0;
            last_report = now;
        }
    }
}
