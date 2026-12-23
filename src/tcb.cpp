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
state_node{this}, wait_node{this}, task{_task}, params{_params}, priority{_priority}, task_name{_task_name}, stack{_size}
{
    if (stack.allocated_successfully()) {
        scheduler_t::ready_tasks_bitmap.set(priority);
        state = READY;
    }
}

void tcb_t::unlink_state_node() noexcept {
    kernel_fault_t ret = state_node.unlink();
    kernel_check(ret);
}

void tcb_t::link_state_node_after(node_t<tcb_t>* target) noexcept {
    kernel_fault_t ret = state_node.link(target);
    kernel_check(ret);
}

void tcb_t::link_state_node_before(node_t<tcb_t>* target) noexcept {
    kernel_fault_t ret = state_node.link_before(target);
    kernel_check(ret);
}

void tcb_t::unlink_wait_node() noexcept {
    kernel_fault_t ret = wait_node.unlink();
    kernel_check(ret);
}

void tcb_t::link_wait_node_after(node_t<tcb_t>* target) noexcept {
    kernel_fault_t ret = wait_node.link(target);
    kernel_check(ret);
}

void tcb_t::link_wait_node_before(node_t<tcb_t>* target) noexcept {
    kernel_fault_t ret = wait_node.link_before(target);
    kernel_check(ret);
}

// have the scheduler create the first dummy task to initialize the ready_tasks_start pointer
tcb_t* tcb_t::create_task(task_t _task, void* _params, uint8_t _priority, const char* _task_name, uint32_t _size) {
    if (_task == nullptr || task_count >= MAX_TASKS || _priority > MAX_PRIORITY) {
        return nullptr;
    }
    tcb_t* new_task = arena_pool_t::allocate(_task, _params, _priority, _task_name, _size);
    if (new_task == nullptr) return nullptr;
    new_task->link_state_node_before(&(scheduler_t::ready_tasks[_priority]));
    return new_task->state_node.get_owner();
}

task_handle_t* tcb_t::rtos_task_create(task_t _task, void* _params, uint8_t _priority, const char* _task_name,  uint32_t _size) {
    if (_priority == IDLE_TASK_PRIORITY) return nullptr;
    return reinterpret_cast<task_handle_t*>(
        tcb_t::create_task(
            _task, _params, _priority, _task_name, _size
        )
    );
}

// call this to inspect the register value for a task anytime it is currently not running (like from another task or a exception handler)
const cpu_regs_t* task_stack_t::debug_frame() const noexcept {
    return reinterpret_cast<const cpu_regs_t*>(sp);
}
