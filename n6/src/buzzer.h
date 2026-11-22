/*
 * Buzzer piezo pasywny (KPT1410) na D6 = PD5, sygnał PWM z TIM1_CH4N, drugi pin do GND.
 * Wysokość dźwięku to częstotliwość PWM, głośność to wypełnienie (0 = cisza).
 * Melodie grają się w tle: buzzer_update wywoływane w pętli przełącza nuty.
 */
#ifndef BUZZER_H
#define BUZZER_H

#include <stdint.h>

#define BUZZER_MAX_VOLUME 5

typedef struct {
    uint16_t hz; /* 0 = pauza */
    uint16_t ms; /* 0 kończy melodię */
} note_t;

void buzzer_init(void);
void buzzer_set_volume(int volume); /* 0..BUZZER_MAX_VOLUME */
void buzzer_play(const note_t *melody); /* przerywa poprzednią melodię */
void buzzer_update(uint32_t now_ms);

/* Gotowe dźwięki */
extern const note_t SOUND_MOVE[];
extern const note_t SOUND_SELECT[];
extern const note_t SOUND_BACK[];
extern const note_t SOUND_EAT[];
extern const note_t SOUND_JUMP[];
extern const note_t SOUND_POINT[];
extern const note_t SOUND_OVER[];
extern const note_t SOUND_START[];
extern const note_t SOUND_SHUTTER[];

#endif
