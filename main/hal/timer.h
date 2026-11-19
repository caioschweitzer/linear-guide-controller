#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t millis(void);
uint64_t micros(void);
void delay_us(uint32_t us);

#ifdef __cplusplus
}
#endif

#endif // TIMER_H
