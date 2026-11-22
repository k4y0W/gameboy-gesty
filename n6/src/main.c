/*
 * GAMEBOY: konsola z menu, grami Snake i Dino, przyciskami, buzzerem i sterowaniem dłonią.
 * Kamera: ESP32-CAM -> UART (IO14 -> D0) -> detektor dłoni (sieć int8 na Cortex-M55,
 * liczona po jednej warstwie, żeby gra nie stawała) -> strefa kadru = kierunek, pięść = akcja.
 * Kamera i sieć pracują tylko w grach przy włączonych gestach; menu obsługują przyciski.
 * Co sekundę statystyki przez USB ST-LINK (USART1, 2 Mbaud, tools/keys.py).
 */
#include <stdio.h>

#include "app.h"
#include "buzzer.h"
#include "camera.h"
#include "frame_protocol.h"
#include "game_screen.h"
#include "gesture.h"
#include "gesture_net.h"
#include "hand.h"
#include "input.h"
#include "lcd.h"
#include "stm32n6xx_hal.h"

#define IMAGE_SIZE CAMERA_SIZE
#define NO_SIGNAL_MS 1000u

static UART_HandleTypeDef huart1;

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
    clock.PeriphClockSelection = RCC_PERIPHCLK_USART1;
    clock.Usart1ClockSelection = RCC_USART1CLKSOURCE_PCLK2;
    if (HAL_RCCEx_PeriphCLKConfig(&clock) != HAL_OK) {
        Error_Handler();
    }
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    uart_pins(GPIOE, GPIO_PIN_5 | GPIO_PIN_6, GPIO_AF7_USART1);
    /* Port ST-LINK: logi do Maca i klawiatura z tools/keys.py. */
    uart_config(&huart1, USART1, 2000000, UART_MODE_TX_RX);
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


/* Napisy bez polskich znaków, bo czcionka ich nie ma. */
static const char *const GESTURE_LABELS[GESTURE_COUNT] = {"SRODEK", "GORA", "DOL", "LEWO", "PRAWO", "PIESC"};

#define HAND_THRESHOLD 0.5f /* od jakiej pewności pole siatki uznajemy za dłoń */
#define DEAD_ZONE 0.15f     /* połowa boku środkowego kwadratu (strefa "prosto") */
#define STABLE_FRAMES 2     /* tyle klatek z rzędu ta sama strefa, zanim zmieni się gest */
#define LABEL_REFRESH_MS 300u

/* Obrót o 180 stopni to po prostu odwrócenie kolejności pikseli (kamera daje obraz do góry nogami). */
static void rotate_frame_180(uint8_t *pixels, int count)
{
    for (int i = 0, j = count - 1; i < j; i++, j--) {
        uint8_t t = pixels[i];
        pixels[i] = pixels[j];
        pixels[j] = t;
    }
}

static uint32_t net_runs;
static uint32_t net_ms_total; /* czas samego liczenia, bez przerw na grę */
static hand_t last_hand;
static gesture_t last_zone = GESTURE_NONE;

static const char *zone_label(void)
{
    return last_hand.found ? GESTURE_LABELS[last_zone] : "BRAK";
}

/* Zamienia gotowy wynik sieci na dłoń i strefę. Zwraca 1, gdy filtr zatwierdził nowy gest. */
static int finish_detection(gesture_filter_t *filter, gesture_t *event)
{
    gn_output_t out = gesture_net_output();
    hand_t hand = hand_detect(out.values, out.height, out.width, out.zero_point, out.scale, HAND_THRESHOLD);
    net_runs++;
    if (settings.mirror) {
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

static int is_game(screen_id_t s)
{
    return s == SCREEN_SNAKE || s == SCREEN_DINO;
}

static void enter_screen(screen_id_t s, uint32_t now)
{
    switch (s) {
    case SCREEN_MENU:
        menu_enter();
        break;
    case SCREEN_SETTINGS:
        settings_enter();
        break;
    case SCREEN_SNAKE:
        snake_screen_enter(now);
        break;
    case SCREEN_DINO:
        dino_screen_enter(now);
        break;
    case SCREEN_SCORES:
        scores_enter();
        break;
    case SCREEN_PHOTO:
        photo_screen_enter(now);
        break;
    case SCREEN_NAME:
        name_screen_enter(now);
        break;
    }
}

static screen_id_t update_screen(screen_id_t s, uint32_t now, const controls_t *c)
{
    switch (s) {
    case SCREEN_MENU:
        return menu_update(now, c);
    case SCREEN_SETTINGS:
        return settings_update(now, c);
    case SCREEN_SNAKE:
        return snake_screen_update(now, c);
    case SCREEN_DINO:
        return dino_screen_update(now, c);
    case SCREEN_SCORES:
        return scores_update(now, c);
    case SCREEN_PHOTO:
        return photo_screen_update(now, c);
    case SCREEN_NAME:
        return name_screen_update(now, c);
    }
    return SCREEN_MENU;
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

    camera_init();
    gesture_filter_t filter;
    gesture_filter_init(&filter, 1, STABLE_FRAMES);
    input_init();
    buzzer_init();
    buzzer_set_volume(settings.volume);

    /* Próba sieci na czarnym obrazie: rozmiar siatki i czas, zanim ruszy konsola. */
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

    screen_id_t screen = SCREEN_MENU;
    enter_screen(screen, HAL_GetTick());
    buzzer_play(SOUND_START);

    uint32_t last_report = HAL_GetTick();
    uint32_t last_frame = 0;
    uint32_t last_label = 0;
    uint32_t frames_in_second = 0;
    int camera_was_on = 0;

    for (;;) {
        uint32_t now = HAL_GetTick();
        controls_t controls = {0};
        controls.buttons = input_poll(now);
        if (controls.buttons.key == 'm' || controls.buttons.key == 'M') {
            settings.mirror = !settings.mirror;
            log_text(text, snprintf(text, sizeof(text), "LUSTRO: %s\r\n", settings.mirror ? "tak" : "nie"));
        }
        if (controls.buttons.key == 'r' || controls.buttons.key == 'R') {
            settings.rotate = !settings.rotate;
            log_text(text, snprintf(text, sizeof(text), "OBROT 180: %s\r\n", settings.rotate ? "tak" : "nie"));
        }

        int camera_for_game = settings.gestures && is_game(screen);
        int camera_for_photo = screen == SCREEN_PHOTO;
        int camera_on = camera_for_game || camera_for_photo;
        if (camera_for_game && !camera_was_on) {
            gesture_filter_init(&filter, 1, STABLE_FRAMES);
            last_hand = (hand_t){0};
            last_zone = GESTURE_NONE;
            last_label = 0;
        }
        camera_was_on = camera_for_game;

        /* Klatki obrabiamy w grze z gestami albo przy robieniu zdjęcia rekordzisty; inaczej opróżniamy bufor. */
        if (camera_poll(now, camera_on, frame_pixels)) {
            frames_in_second++;
            last_frame = now;
            if (settings.rotate) {
                rotate_frame_180(frame_pixels, IMAGE_SIZE * IMAGE_SIZE);
            }
            if (camera_for_game) {
                if (!gesture_net_busy()) {
                    gesture_net_start(frame_pixels); /* kopiuje obraz, więc bufor można nadpisać */
                }
                game_screen_preview(frame_pixels, settings.mirror, &last_hand, DEAD_ZONE);
            } else if (camera_for_photo) {
                photo_screen_frame(frame_pixels);
            }
        }

        /* Jedna warstwa sieci na obieg: najdłuższa trwa kilkanaście ms; podczas zdjęcia sieć nie liczy. */
        if (camera_for_game && gesture_net_busy()) {
            uint32_t t0 = HAL_GetTick();
            int done = gesture_net_step();
            net_ms_total += HAL_GetTick() - t0;
            if (done) {
                gesture_t event;
                if (finish_detection(&filter, &event)) {
                    controls.has_gesture = 1;
                    controls.gesture = event;
                    log_text(text, snprintf(text, sizeof(text), "GEST: %s\r\n", GESTURE_LABELS[event]));
                }
            }
        }
        controls.hand_found = camera_for_game && last_hand.found;
        controls.zone = last_zone;

        if (controls.buttons.pressed) {
            extern int menu_debug_cursor;
            log_text(text, snprintf(text, sizeof(text), "wcisniete=%02x ekran=%d kursor=%d\r\n",
                                    (unsigned)controls.buttons.pressed, (int)screen, menu_debug_cursor));
        }
        screen_id_t next = update_screen(screen, now, &controls);
        if (next != screen) {
            screen = next;
            enter_screen(screen, HAL_GetTick());
            last_label = 0;
        }

        /* Ekran mógł się właśnie zmienić na menu: wtedy już nic nie rysujemy w prawym panelu. */
        if (settings.gestures && is_game(screen) && now - last_label >= LABEL_REFRESH_MS) {
            /* Odświeżane co chwilę, bo gra mogła wyczyścić prawy panel. */
            last_label = now;
            game_screen_gesture(zone_label(), (int)(last_hand.score * 100.0f + 0.5f));
        }
        buzzer_update(HAL_GetTick());

        if (now - last_report >= 1000u) {
            int camera_ok = now - last_frame <= NO_SIGNAL_MS;
            log_text(text, snprintf(text, sizeof(text),
                                    "ekran=%d kamera=%s fps=%lu gesty=%s dlon=%s x=%d%% y=%d%% pewnosc=%d%% "
                                    "siec=%lums detekcje=%lu zle_ramki=%lu przepelnienia=%lu\r\n",
                                    (int)screen, camera_ok ? "ok" : "BRAK", (unsigned long)frames_in_second,
                                    camera_on ? "tak" : "nie", zone_label(), (int)(last_hand.x * 100.0f),
                                    (int)(last_hand.y * 100.0f), (int)(last_hand.score * 100.0f),
                                    (unsigned long)(net_runs ? net_ms_total / net_runs : 0),
                                    (unsigned long)net_runs,
                                    (unsigned long)camera_stats().bad,
                                    (unsigned long)camera_stats().overflows));
            net_runs = 0;
            net_ms_total = 0;
            frames_in_second = 0;
            last_report = now;
        }
    }
}
