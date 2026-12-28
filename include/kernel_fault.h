#ifndef KERNEL_FAULT_H
#define KERNEL_FAULT_H

#include <stdint.h>

// status codes for core kernel operations
enum class kernel_fault_t : uint8_t {
    ALL_OK = 0,
    INVALID_NODE_LINK = 1,
    INVALID_NODE_UNLINK = 2,
    INVALID_SCHEDULER_STATE = 3,
    STACK_OVERFLOW = 4,
    INVALID_CONTEXT_SWITCH = 5,
    TASK_ALLOCATION_FAILURE = 6,
    FAULT_UNKNOWN = 7
};

// recommended to override in config.h
[[noreturn]] void kernel_fault_handler() noexcept;

inline void kernel_check(kernel_fault_t fault) noexcept {
    // can inspect this with debugger when kernel_fault_handler triggers
    static volatile kernel_fault_t last_kernel_fault = kernel_fault_t::ALL_OK;
    if (fault != kernel_fault_t::ALL_OK) {
        last_kernel_fault = fault;
        kernel_fault_handler();
    }
}

inline void trigger_kernel_fault(kernel_fault_t fault) noexcept {
    kernel_check(fault);
}

#endif

