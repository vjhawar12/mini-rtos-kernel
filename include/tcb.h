#ifndef TCB_H
#define TCB_H

#include <functional>
#include <stdint.h>
#include <stddef.h>
#include "config.h"
#include "node.h"
#include "scheduler.h"

class tcb_t; 

typedef void(*task_t)(void*);

enum exec_state_t {
    RUNNING,
    READY,
    BLOCKING,
    SUSPENDED,
};

// opaque handle to avoid returning a tcb_t* directly so caller can't modify internal state 
// this is a forward declaration that is explicitly never defined so the caller can never access any internal fields because none are defined
class task_handle_t;

class stack_pool_t {
protected:
    alignas(8) static uint8_t stack_buffer[STACK_POOL_SIZE];
    static uint32_t total_bytes_used;
};

struct cpu_regs_t {
    uint32_t r4;
    uint32_t r5;
    uint32_t r6;
    uint32_t r7;
    uint32_t r8;
    uint32_t r9;
    uint32_t r10;
    uint32_t r11;
    uint32_t r0;
    uint32_t r1;
    uint32_t r2;
    uint32_t r3;
    uint32_t r12;
    uint32_t lr;
    uint32_t pc;
    uint32_t xpsr;
};


/* 
Cortex-M Invariants:
- Memory is organized from high addresses to low addresses
- Stack Pointer decends 
- The pool never allocates beyond its capacity.
- Every allocated stack is 8-byte aligned.
- Failed allocations do not modify total_bytes_used.
- Allocations < MIN_TASK_SIZE are rejected.
- Exact-fit allocations succeed.
- Allocations cannot overlap.
*/
class task_stack_t : private stack_pool_t {
private:
    uint8_t* top = 0;
    uint32_t size = 0;
    uint8_t* sp = 0;
    bool allocation_successful = false;
    constexpr static uint8_t ALIGNED = 8;
public:
    task_stack_t(uint32_t requested_bytes) {
        if (requested_bytes >= MIN_TASK_SIZE && requested_bytes <= STACK_POOL_SIZE) {
            uint32_t requested_bytes_aligned = (requested_bytes + ALIGNED - 1) & ~(ALIGNED - 1);
            uint32_t remaining_bytes = STACK_POOL_SIZE - total_bytes_used;
            if (requested_bytes_aligned <= remaining_bytes) {
                this->top = &stack_buffer[remaining_bytes];
                this->size = requested_bytes_aligned;
                this->sp = top;
                total_bytes_used += requested_bytes_aligned;
                allocation_successful = true;
            }
        }
    }

    uint32_t get_sp() {return (uint32_t)sp;}
    void set_sp(uint8_t* new_sp) {sp = new_sp;}
    bool allocated_successfully() {return allocation_successful;}
    // debug method to inspect register values with debugger
    const cpu_regs_t* debug_frame() const noexcept;
};

class arena_pool_t;

extern "C" void PendSV_Handler();

class condition_t {
private:
    typedef bool(*cond_fn_t)(void*);
    cond_fn_t cond_fn;
    void* args;
public:
    static inline bool default_condition(void* ctx) {
        (void)ctx;
        return true;
    }
    condition_t() {
        this->cond_fn = default_condition;
        this->args = nullptr;
    }
    condition_t(cond_fn_t cond_fn, void* args) {
        this->cond_fn = cond_fn;
        this->args = args;
    }
    bool operator()() const {
        return this->cond_fn(this->args);
    }
};

/* 
TCBs are constructed in statically reserved memory	
TCB addresses satisfy their alignment requirements
Arena cannot be exhausted beyond its capacity
Failed stack allocation doesn't consume an arena slot	
Failed object construction is handled with correct lifetime semantics
*/
class tcb_t {
private:
    // forbidding heap allocation of tcb_t structure both inside the RTOS kernel and externally by users
    static void* operator new(size_t) = delete;
    static void* operator new[](size_t) = delete;
    // explicitly defining placement new so it can be used from inside the RTOS kernel but not externally (as its private)
    static void* operator new(size_t, void* ptr) noexcept {return ptr;}
    static void operator delete(void*, void*) noexcept {}
    // hiding the constructor from users; requiring indirect construction
    tcb_t(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size);
    // have the scheduler create the first dummy task to initialize the ready_tasks_start pointer
    // private create_task function that returns tcb_t* used internally
    static tcb_t* create_task(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size, bool critical);
    static int task_count;
    bool boostable = false;
    bool is_critical = false;
    // intrusive pointer instance to track the state in a doubly linked list without using STL List
    node_t<tcb_t> state_node{};
    // intrusive pointer instance to track when task is waiting for an event
    node_t<tcb_t> wait_node{};
    node_t<timer_base_t> exec_timers{};
    #if BOOSTING_ENABLED
    // intrusive pointer instance to track when a boostable task has been starved
    // only tasks that are ready (not running/blocking/suspended/boosted) can have a linked starvation node
    node_t<tcb_t>  starvation_node{};
    // intrusive pointer instance to track tasks that are in the boosted queue
    node_t<tcb_t> boosted_node{};
    // intrusive pointer instance to track tasks in the critical task queue
    node_t<tcb_t> critical_node{};
    #endif

public:
    task_t task = nullptr;
    void* params = nullptr;
    uint8_t priority = 0;
    exec_state_t state = SUSPENDED;
    const char* task_name = "task";
    task_stack_t stack;
    // wake up time for thread if its sleeping
    uint64_t wake_up_tick = 0;
    // deadline while waiting for a mutex
    uint64_t mutex_deadline = 0;
    // task actively waiting for mutex
    bool active_mutex = false;
    // use if blocking based until condition true
    condition_t condition;
    uint64_t last_tick_scheduled = 0;
    uint64_t starvation_deadline = 0;
    uint64_t starvation_period = 0;
    inline void unlink_state_node() noexcept {
        kernel_fault_t ret = state_node.unlink();
        kernel_check(ret);
    }
    inline void link_state_node_after(node_t<tcb_t>* target) noexcept {
        kernel_fault_t ret = state_node.link(target);
        kernel_check(ret);
    }
    inline void link_state_node_before(node_t<tcb_t>* target) noexcept {
        kernel_fault_t ret = state_node.link_before(target);
        kernel_check(ret);
    }
    inline void unlink_wait_node() noexcept {
        kernel_fault_t ret = wait_node.unlink();
        kernel_check(ret);
    }
    inline void link_wait_node_after(node_t<tcb_t>* target) noexcept {
        kernel_fault_t ret = wait_node.link(target);
        kernel_check(ret);
    }
    inline void link_wait_node_before(node_t<tcb_t>* target) noexcept {
        kernel_fault_t ret = wait_node.link_before(target);
        kernel_check(ret);
    }

    #if BOOSTING_ENABLED
    inline void unlink_starvation_node() noexcept {
        kernel_fault_t ret = starvation_node.unlink();
        kernel_check(ret);
    }
    inline void link_starvation_node_before(node_t<tcb_t>*target) noexcept {
        kernel_fault_t ret = starvation_node.link_before(target);
        kernel_check(ret);
    }
    inline void link_starvation_node_after(node_t<tcb_t>*target) noexcept {
        kernel_fault_t ret = starvation_node.link(target);
        kernel_check(ret);
    }
    inline void unlink_boosted_node() noexcept {
        kernel_fault_t ret = boosted_node.unlink();
        kernel_check(ret);
    }
    inline void link_boosted_node_before(node_t<tcb_t>*target) noexcept {
        kernel_fault_t ret = boosted_node.link_before(target);
        kernel_check(ret);
    }
    inline void link_boosted_node_after(node_t<tcb_t>*target) noexcept {
        kernel_fault_t ret = boosted_node.link(target);
        kernel_check(ret);
    }
    inline bool is_starved() {
        return boostable && state == READY && scheduler_t::get_current_tick() - last_tick_scheduled >= starvation_period;
    }
    inline bool is_boostable() {
        return boostable; 
    }
    inline bool is_boosted() {
        return !boosted_node.is_detached();
    }
    #endif
    #if CRITICAL_TASKS_ENABLED
    inline void unlink_critical_node() noexcept {
        kernel_fault_t ret = critical_node.unlink();
        kernel_check(ret);
    }
    inline void link_critical_node_before(node_t<tcb_t>*target) noexcept {
        kernel_fault_t ret = critical_node.link_before(target);
        kernel_check(ret);
    }
    inline void link_critical_node_after(node_t<tcb_t>*target) noexcept {
        kernel_fault_t ret = critical_node.link(target);
        kernel_check(ret);
    }
    #endif
    // last updated right when the pendSV handler schedules the task
    uint32_t exec_ticks;
    uint32_t exec_time_last;
    // public function exposed to user to create new rtos tasks -- returns a safe task_handle_t*
    static task_handle_t* rtos_task_create(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size); 
    #if BOOSTING_ENABLED
    static task_handle_t* rtos_task_create(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size, uint64_t starvation_period);
    #endif
    #if CRITICAL_TASKS_ENABLED
    static task_handle_t* rtos_task_create_critical(task_t _task, void* _params, uint8_t _priority, const char* _task_name,  uint32_t _size);
    #endif
    friend class scheduler_t;
    friend class arena_pool_t;
    template <timer_mode_t mode, uint32_t deadline>
    friend class exec_timer_t;
    friend void ::PendSV_Handler(void);
};

#endif
