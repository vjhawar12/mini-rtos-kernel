#include "cpu_port.h"

__attribute__((weak)) uint32_t get_exec_timer_ticks(void) {
    return DWT->CYCCNT;
}

__attribute__((weak)) void exec_timer_init(void) {
    // Enable trace and debug block DEMCR (Debug Exception and Monitor Control Register 
    KIN1_DEMCR |= KIN1_TRCENA_BIT;
    // init cycle counter
    KIN1_DWT_CONTROL |= (1U << 0);
    // reset cycle counter
    DWT->CYCCNT = 0x0;
}