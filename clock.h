/* System time: +1 every 10 ms (SysTick, see main.c) */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#define TICKS_PER_S 100

uint32_t CLOCK_Ticks(void);

static inline bool CLOCK_Passed(uint32_t now, uint32_t when)   // works across the overflow
{
    return (int32_t)(now - when) >= 0;
}

#endif
