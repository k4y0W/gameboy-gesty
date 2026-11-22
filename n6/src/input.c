#include "input.h"

#include "stm32n6xx_hal.h"

#define DEBOUNCE_MS 15u
#define KEY_HOLD_MS 180u /* klawisz z Maca udaje trzymanie przez chwilę */

/*
 * Niebieski przycisk USER (B1, PC13, naciśnięty = stan wysoki) zastępuje przyciski,
 * dopóki nie są podłączone: krótko = DOL (następna pozycja), dłużej = A, bardzo długo = B.
 */
#define USER_A_MS 500u
#define USER_B_MS 1500u

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t bit;
} button_pin_t;

/* Piny według schematu płytki konsoli (obrót o 180°: GORA<->DOL, LEWO<->PRAWO, A<->START). */
static const button_pin_t BUTTONS[] = {
    {GPIOF, GPIO_PIN_5, BTN_DOWN},   /* A0 (obrócone: dawniej GORA) */
    {GPIOC, GPIO_PIN_10, BTN_UP},    /* A1 (obrócone: dawniej DOL) */
    {GPIOF, GPIO_PIN_6, BTN_RIGHT},  /* A2 (obrócone: dawniej LEWO) */
    {GPIOA, GPIO_PIN_2, BTN_LEFT},   /* A3 (obrócone: dawniej PRAWO) */
    {GPIOD, GPIO_PIN_0, BTN_START},  /* D2 (zamienione z START) */
    {GPIOE, GPIO_PIN_0, BTN_B},      /* D4 */
    {GPIOE, GPIO_PIN_10, BTN_A},     /* D5 (fizyczny START działa jako A) */
};
#define BUTTON_COUNT (sizeof(BUTTONS) / sizeof(BUTTONS[0]))

static uint8_t stable;        /* stan po odfiltrowaniu drgań styków */
static uint8_t candidate;
static uint32_t candidate_since;
static uint8_t key_bits;
static uint32_t key_until;
static uint8_t user_down;
static uint32_t user_since;
static uint8_t user_b_sent;

void input_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {0};
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    for (unsigned i = 0; i < BUTTON_COUNT; i++) {
        gpio.Pin = BUTTONS[i].pin;
        HAL_GPIO_Init(BUTTONS[i].port, &gpio);
    }
    gpio.Pin = GPIO_PIN_13;
    gpio.Pull = GPIO_NOPULL; /* na płytce jest już rezystor do masy */
    HAL_GPIO_Init(GPIOC, &gpio);
}

/* Przycisk USER: zdarzenie przy puszczeniu (krótko/dłużej) albo po 1,5 s trzymania (B). */
static uint8_t user_button(uint32_t now)
{
    uint8_t down = HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13) == GPIO_PIN_SET;
    uint8_t event = 0;
    if (down && !user_down) {
        user_since = now;
        user_b_sent = 0;
    }
    if (down && !user_b_sent && now - user_since >= USER_B_MS) {
        event = BTN_B;
        user_b_sent = 1;
    }
    if (!down && user_down && !user_b_sent) {
        uint32_t held = now - user_since;
        if (held >= DEBOUNCE_MS) {
            event = held >= USER_A_MS ? BTN_A : BTN_DOWN;
        }
    }
    user_down = down;
    return event;
}

static uint8_t read_buttons(void)
{
    uint8_t bits = 0;
    for (unsigned i = 0; i < BUTTON_COUNT; i++) {
        if (HAL_GPIO_ReadPin(BUTTONS[i].port, BUTTONS[i].pin) == GPIO_PIN_RESET) {
            bits |= BUTTONS[i].bit;
        }
    }
    return bits;
}

static uint8_t key_to_button(char c)
{
    switch (c) {
    case 'w': case 'W': return BTN_UP;
    case 's': case 'S': return BTN_DOWN;
    case 'a': case 'A': return BTN_LEFT;
    case 'd': case 'D': return BTN_RIGHT;
    case ' ': case 'j': case 'J': return BTN_A;
    case 'k': case 'K': case 0x7F: case 0x08: return BTN_B;
    case '\r': case '\n': return BTN_START;
    default: return 0;
    }
}

input_t input_poll(uint32_t now)
{
    input_t in = {0, 0, 0};

    uint8_t raw = read_buttons();
    if (raw != candidate) {
        candidate = raw;
        candidate_since = now;
    }
    uint8_t previous = stable;
    if (now - candidate_since >= DEBOUNCE_MS) {
        stable = candidate;
    }
    in.pressed = (uint8_t)(stable & ~previous);
    in.pressed |= user_button(now);

    if (USART1->ISR & USART_ISR_ORE) {
        USART1->ICR = USART_ICR_ORECF;
    }
    if (USART1->ISR & USART_ISR_RXNE_RXFNE) {
        char c = (char)USART1->RDR;
        uint8_t bit = key_to_button(c);
        if (bit) {
            /* Każdy znak to naciśnięcie (jak autopowtarzanie klawiatury), a przez chwilę też trzymanie. */
            in.pressed |= bit;
            key_bits |= bit;
            key_until = now + KEY_HOLD_MS;
        } else {
            in.key = c;
        }
    }
    if (key_bits && (int32_t)(now - key_until) >= 0) {
        key_bits = 0;
    }
    in.held = (uint8_t)(stable | key_bits);
    return in;
}
