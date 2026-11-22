#include "buzzer.h"

#include <stddef.h>

#include "stm32n6xx_hal.h"

#define COUNTER_HZ 1000000u /* licznik timera tyka co 1 us */

/* Wypełnienie w promilach dla poziomów głośności; piezo jest najgłośniejsze przy 50%. */
static const uint16_t VOLUME_PERMILLE[BUZZER_MAX_VOLUME + 1] = {0, 10, 30, 80, 200, 500};

static int volume = 3;
static const note_t *melody;
static uint32_t note_end;
static int playing;

const note_t SOUND_MOVE[] = {{1800, 15}, {0, 0}};
const note_t SOUND_SELECT[] = {{1500, 40}, {2500, 60}, {0, 0}};
const note_t SOUND_BACK[] = {{2000, 40}, {1200, 60}, {0, 0}};
const note_t SOUND_EAT[] = {{2400, 30}, {3200, 30}, {0, 0}};
const note_t SOUND_JUMP[] = {{900, 25}, {1400, 25}, {0, 0}};
const note_t SOUND_POINT[] = {{2600, 50}, {0, 30}, {2600, 80}, {0, 0}};
const note_t SOUND_OVER[] = {{800, 120}, {600, 120}, {400, 250}, {0, 0}};
const note_t SOUND_START[] = {{1047, 80}, {1319, 80}, {1568, 80}, {2093, 160}, {0, 0}};
const note_t SOUND_SHUTTER[] = {{3200, 18}, {0, 15}, {2200, 22}, {0, 0}};

static void output_tone(uint16_t hz)
{
    if (hz == 0 || volume == 0) {
        TIM1->CCR4 = 0;
        return;
    }
    uint32_t period = COUNTER_HZ / hz;
    TIM1->ARR = period - 1u;
    TIM1->CCR4 = period * VOLUME_PERMILLE[volume] / 1000u;
    TIM1->EGR = TIM_EGR_UG;
}

/* Zegar timerów zależy od dzielników RCC, więc mierzymy go względem SysTick (1 ms). */
static uint32_t measure_timer_clock(void)
{
    TIM1->PSC = 999u;
    TIM1->ARR = 0xFFFFu;
    TIM1->EGR = TIM_EGR_UG;
    TIM1->CR1 = TIM_CR1_CEN;
    uint32_t start = HAL_GetTick();
    while (HAL_GetTick() == start) {
    }
    uint16_t c0 = (uint16_t)TIM1->CNT;
    HAL_Delay(20);
    uint16_t c1 = (uint16_t)TIM1->CNT;
    TIM1->CR1 = 0;
    uint32_t ticks = (uint16_t)(c1 - c0);
    return ticks * 1000u * 1000u / 20u; /* (PSC+1) = 1000, 20 ms */
}

void buzzer_init(void)
{
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_TIM1_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin = GPIO_PIN_5; /* D6 = PD5, TIM1_CH4N */
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF1_TIM1;
    HAL_GPIO_Init(GPIOD, &gpio);

    uint32_t clock = measure_timer_clock();
    TIM1->PSC = clock / COUNTER_HZ - 1u;
    /* Kanał 4, wyjście komplementarne CH4N: tylko ono jest na pinie buzzera. */
    TIM1->CCMR2 = TIM_CCMR2_OC4M_1 | TIM_CCMR2_OC4M_2 | TIM_CCMR2_OC4PE; /* PWM tryb 1 */
    TIM1->CCER = TIM_CCER_CC4NE;
    TIM1->CCR4 = 0;
    TIM1->ARR = 999u;
    TIM1->BDTR = TIM_BDTR_MOE; /* timer zaawansowany: bez MOE wyjście milczy */
    TIM1->EGR = TIM_EGR_UG;
    TIM1->CR1 = TIM_CR1_ARPE | TIM_CR1_CEN;
}

void buzzer_set_volume(int v)
{
    volume = v < 0 ? 0 : (v > BUZZER_MAX_VOLUME ? BUZZER_MAX_VOLUME : v);
    if (!playing) {
        output_tone(0);
    }
}

void buzzer_play(const note_t *m)
{
    melody = m;
    playing = 1;
    note_end = HAL_GetTick() + melody->ms;
    output_tone(melody->hz);
}

void buzzer_update(uint32_t now_ms)
{
    if (!playing || (int32_t)(now_ms - note_end) < 0) {
        return;
    }
    melody++;
    if (melody->ms == 0) {
        playing = 0;
        output_tone(0);
        return;
    }
    note_end = now_ms + melody->ms;
    output_tone(melody->hz);
}
