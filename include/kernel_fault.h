#ifndef KERNEL_FAULT_H
#define KERNEL_FAULT_H

#include <stdint.h>

// status codes for core kernel operations
enum class kernel_fault_t : uint8_t {
    ALL_OK,
    INVALID_NODE_LINK,
    INVALID_NODE_UNLINK,
    INVALID_SCHEDULER_STATE,
    STACK_OVERFLOW,
    INVALID_CONTEXT_SWITCH
};

// recommended to override in config.h
[[noreturn]] void kernel_fault_handler() noexcept;

inline void kernel_check(kernel_fault_t fault) noexcept {
    // can inspect this with debugger when kernel_fault_handler triggers
    static kernel_fault_t last_kernel_fault = kernel_fault_t::ALL_OK;
    if (fault != kernel_fault_t::ALL_OK) {
        last_kernel_fault = fault;
        kernel_fault_handler();
    }
}

#endif

