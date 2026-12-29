#include "tcb.h"
#include "config.h"
#include "scheduler.h"
#include "node.h"
#include "kernel_fault.h"

int tcb_t::task_count = 0;
uint32_t stack_pool_t::total_bytes_used = 0;
alignas(8) uint8_t stack_pool_t::stack_buffer[STACK_POOL_SIZE] = {};

class arena_pool_t {
protected:
    // cortex m requires 8 byte alignment but tcb_t might have other alignment constraints
    alignas(8) alignas(tcb_t) static uint8_t arena_pool[sizeof(tcb_t) * MAX_TASKS];
public:
    static tcb_t* allocate(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t size) {
        if (tcb_t::task_count < MAX_TASKS) {
            tcb_t* new_task = new (
                arena_pool_t::arena_pool + (sizeof(tcb_t) * tcb_t::task_count)
            ) tcb_t(_task, _params, _priority, _task_name, size);
            if (!new_task->stack.allocated_successfully()) {
                new_task->~tcb_t();
                return nullptr;
            }
            tcb_t::task_count++;
            return new_task;
        }
        return nullptr;
    }
};

alignas(8) uint8_t arena_pool_t::arena_pool[sizeof(tcb_t) * MAX_TASKS] = {};

tcb_t::tcb_t(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size) :
state_node{this}, wait_node{this}, 
#if BOOSTING_ENABLED
starvation_node{this}, boosted_node{this},
#endif
task{_task}, params{_params}, priority{_priority}, task_name{_task_name}, 
stack{_size} {}

// have the scheduler create the first dummy task to initialize the ready_tasks_start pointer
tcb_t* tcb_t::create_task(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size, bool critical) {
    if (_task == nullptr || task_count >= MAX_TASKS || _priority > MAX_PRIORITY) {
        return nullptr;
    }
    tcb_t* new_task = arena_pool_t::allocate(_task, _params, _priority, _task_name, _size);
    if (new_task == nullptr || !new_task->stack.allocated_successfully()) {
        if (_priority == IDLE_TASK_PRIORITY) {
            trigger_kernel_fault(kernel_fault_t::TASK_ALLOCATION_FAILURE);
        } else {
            return nullptr;
        }
    }
    new_task->is_critical = critical;
    return new_task;
}

task_handle_t* tcb_t::rtos_task_create(task_t _task, void* _params, uint8_t _priority, const char* _task_name,  uint32_t _size) {
    if (_priority == IDLE_TASK_PRIORITY) return nullptr;
    tcb_t* tcb = tcb_t::create_task(
            _task, _params, _priority, _task_name, _size, false
        );
    if (tcb == nullptr) {
        return nullptr;
    }
    scheduler_t::make_ready(tcb);
    task_handle_t* handle =  reinterpret_cast<task_handle_t*>(tcb);
    return handle;
}

#if BOOSTING_ENABLED
task_handle_t* tcb_t::rtos_task_create(task_t _task, void* _params, uint8_t _priority, const char* _task_name,  uint32_t _size, uint64_t starvation_period) {
    if (_priority == IDLE_TASK_PRIORITY) return nullptr;
    tcb_t* task = tcb_t::create_task(
            _task, _params, _priority, _task_name, _size, false
            );
    if (task != nullptr) {
        if (starvation_period < MIN_STARVATION_PERIOD) {
            starvation_period = MIN_STARVATION_PERIOD;
        }
        task->starvation_period = starvation_period;
        task->boostable = true;
    }
    if (task == nullptr) {
        return nullptr;
    }
    scheduler_t::make_ready(task);
    return reinterpret_cast<task_handle_t*>(task);
}
#endif

#if CRITICAL_TASKS_ENABLED
task_handle_t* tcb_t::rtos_task_create_critical(task_t _task, void* _params, uint8_t _priority, const char* _task_name,  uint32_t _size) {
    if (_priority == IDLE_TASK_PRIORITY) return nullptr;
    tcb_t* tcb = tcb_t::create_task(
            _task, _params, _priority, _task_name, _size, true
        );
    if (tcb == nullptr) {
        return nullptr;
    }
    node_t<tcb_t>* critical_tasks_head = scheduler_t::critical_tasks.get_next();
    while (critical_tasks_head != &scheduler_t::critical_tasks) {
        if (critical_tasks_head->get_owner()->priority <= tcb->priority) {
            tcb->link_critical_node_before(critical_tasks_head);
            break;
        }
        critical_tasks_head = critical_tasks_head->get_next();
    }
    scheduler_t::make_ready(tcb);
    task_handle_t* handle =  reinterpret_cast<task_handle_t*>(tcb);
    return handle;
}
#endif

// call this to inspect the register value for a task anytime it is currently not running (like from another task or a exception handler)
const cpu_regs_t* task_stack_t::debug_frame() const noexcept {
    return reinterpret_cast<const cpu_regs_t*>(sp);
}
