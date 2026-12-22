#include "kernel_fault.h"
#include "cpu_port.h"

[[noreturn, gnu::weak, gnu::noinline]] void kernel_fault_handler() noexcept {
    __disable_irq();
    while (1) {
        __WFI();
    }
}

