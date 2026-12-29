#include "scheduler.h"
#include "config.h"
#include "kernel_fault.h"
#include "tcb.h"
#include "cpu_port.h"

// array of lists of nodes organized by priority to track ready tasks
// default constructor invoked which creates the sentinel nodes
node_t<tcb_t> scheduler_t::ready_tasks[MAX_PRIORITY + 1] = {};
std::bitset<MAX_PRIORITY + 1> scheduler_t::ready_tasks_bitmap = {};
// list of nodes for blocking tasks (not running; waiting on external condition)
// default constructor invoked to create sentinel node
node_t<tcb_t> scheduler_t::blocking_tasks = {};
node_t<tcb_t> scheduler_t::blocking_condition_tasks = {};
// list of nodes for suspended tasks (not able to run until out of suspended state)
// default constructor invoked to create sentinel node
node_t<tcb_t> scheduler_t::suspended_tasks = {};
node_t<tcb_t> scheduler_t::starvation_tasks = {};
#if BOOSTING_ENABLED
// list of nodes for boosted tasks
// default constructor invoked to create sentinel node
node_t<tcb_t> scheduler_t::boosted_tasks = {};
uint8_t scheduler_t::boosted_count = 0;
#endif
#if CRITICAL_TASKS_ENABLED
// list of nodes for critical tasks
// default constructor invoked to create sentinel node
node_t<tcb_t> scheduler_t::critical_tasks = {};
#endif
template <timer_mode_t mode, uint32_t duration>
node_t<wall_timer_t<mode, duration>> scheduler_t::wall_timers = {};
tcb_t* scheduler_t::running_task = nullptr;
tcb_t* scheduler_t::next_task_to_run = nullptr;
tcb_t* scheduler_t::idle_task_handle = nullptr;
uint64_t scheduler_t::current_tick = 0;
node_t<tcb_t> dummy_nodes[MAX_PRIORITY + 1];
bool scheduler_t::scheduler_started = false;
volatile bool wake_up = false;
// dummy instance for idle task initialization
scheduler_t scheduler_t::instance{};

extern "C" void SysTick_Handler();
extern "C" void PendSV_Handler();
extern "C" uint32_t SysTick_Config(uint32_t ticks);

int scheduler_t::find_highest_priority_ready_tasks() {
    for (int i = MAX_PRIORITY; i >= 0; i--) {
        if (scheduler_t::ready_tasks_bitmap.test(i) && !scheduler_t::ready_tasks[i].is_empty()) {
            return i;
        }
    }
    return 0;
}

void exit_idle_task() {
    wake_up = true;
    // memory barrier to ensure wake_up is visible before __sev()
    __dsb();
    __sev();
}

inline void enter_idle_task() {
    wake_up = false;
}

// scheduler should call __sev() and set wake_up when a non-idle task is ready to be scheduled
void idle_task(void* params) {
    (void)params;
    while(1) {
        // exit upon wake_up = true and __sev()
        while (!wake_up) {
            __wfe();
        }
    }
}

// private constructor to create idle task before main() runs
scheduler_t::scheduler_t() noexcept {
    idle_task_handle = tcb_t::create_task(
        &idle_task, 
        nullptr, 
        IDLE_TASK_PRIORITY, 
        "idle task", 
        MIN_TASK_SIZE,
        false
    );
    if (idle_task_handle == nullptr) {
        trigger_kernel_fault(kernel_fault_t::FAULT_UNKNOWN);
    }
}

#if BOOSTING_ENABLED
void scheduler_t::update_boosted_list(node_t<tcb_t>* head) noexcept {
    // walk through the list of starved tasks which contains just the tasks eligible for boosting
    // and add them to the boosted task list
    // each boosted task would have a fixed timeslice and after execution would be immediately removed from the boosted list
    head->get_owner()->unlink_starvation_node();
    head->get_owner()->link_boosted_node_before(&scheduler_t::boosted_tasks);
}
#endif

#if BOOSTING_ENABLED
void scheduler_t::compute_starvation_deadline(tcb_t* task) noexcept {
    if (task->is_boostable()) {
        task->starvation_deadline = scheduler_t::get_current_tick() + task->starvation_period;
        node_t<tcb_t>* head = scheduler_t::starvation_tasks.get_next();
        while (
            head != &scheduler_t::starvation_tasks && 
            head->get_owner()->starvation_deadline <= task->starvation_deadline
        ) {
            head = head->get_next();
        }
        kernel_fault_t ret = task->starvation_node.link_before(head);
        kernel_check(ret);   
    }
}
#endif

#if BOOSTING_ENABLED
void scheduler_t::cancel_starvation_deadline(tcb_t* task) noexcept {
    if (!task->starvation_node.is_detached()) {
        task->unlink_starvation_node();
    }
}
#endif

void scheduler_t::make_ready(tcb_t* task) noexcept {
    if (task->priority > IDLE_TASK_PRIORITY) {
        task->link_state_node_before(&(scheduler_t::ready_tasks[task->priority]));
        scheduler_t::ready_tasks_bitmap.set(task->priority);
        task->state = READY;
        #if BOOSTING_ENABLED
        scheduler_t::compute_starvation_deadline(task);
        #endif
    }
}

bool scheduler_t::scheduler_start() {
    if (!scheduler_t::scheduler_started) {
        uint32_t return_code = SysTick_Config(MAIN_CLOCK_FREQ / 1000);
        if (return_code != 0) {
            // update errno
            return false;
        }
        // schedule the first task
        scheduler_t::select_next_task();
        if (next_task_to_run == nullptr) {
            return false;
        }
        running_task = next_task_to_run;
        #if BOOSTING_ENABLED
        scheduler_t::cancel_starvation_deadline(running_task);
        #endif
        // set PendSV interrupt priority to the lowest priority so it never preempts hardware interrupts
        set_pendsv_lowest_prio();
        // set the initial value of the process stack pointer to the idle task's SP
        set_psp(scheduler_t::running_task->stack.get_sp());
        scheduler_t::scheduler_started = true;
        // launch the first task
        running_task->task(running_task->params);
	    return true;
    }
    return false;
}

#if BOOSTING_ENABLED
void scheduler_t::process_starvation_deadlines() noexcept {
    node_t<tcb_t>* head = &scheduler_t::starvation_tasks;
    uint64_t now = scheduler_t::get_current_tick();
    // iterate over starvation tasks to find the first element whose starvation deadline has elapsed
    // and insert that element plus all the rest right after it into the boosted tasks list
    while (!scheduler_t::starvation_tasks.is_empty() && scheduler_t::boosted_count < MAX_BOOSTED_TASKS) {
        head = scheduler_t::starvation_tasks.get_next();
        if (head->get_owner()->starvation_deadline <= now) {
            scheduler_t::update_boosted_list(head);
            scheduler_t::boosted_count++;
        } else {
            break;
        }
    }
}
#endif

/*
scheduling priority order:
    1. critical tasks
    2. boosted tasks (if enabled)
    3. tasks from high priority to low priority
    4. idle task if no tasks are ready

critical tasks can only be pre-empted by higher-priority critical tasks
boosted tasks get a fixed short timeslice and the kernel schedules them regularly
idle task puts CPU in low power mode and runs until a non-idle task is ready
other tasks get scheduled based on priority and run until they're interrupted/pre-empted
*/

void scheduler_t::select_next_task() {
    int index = find_highest_priority_ready_tasks();
    // if a critical task is available then schedule it immediately
    #if CRITICAL_TASKS_ENABLED
    if (!scheduler_t::critical_tasks.is_empty()) {
        if (scheduler_t::running_task->is_critical) {
            node_t<tcb_t>* more_critical_task = scheduler_t::running_task->critical_node.get_prev();
            if (!more_critical_task->is_sentinel()) {
                next_task_to_run = more_critical_task->get_owner();
            }
        } else {
            next_task_to_run = scheduler_t::critical_tasks.get_next()->get_owner();
        }
        exit_idle_task();
    } else
    #endif
    // check for any boosted tasks
    #if BOOSTING_ENABLED
    if (!boosted_tasks.is_empty()) {
        node_t<tcb_t>* boosted_tasks_start = boosted_tasks.get_next();
        next_task_to_run = boosted_tasks_start->get_owner();
        exit_idle_task();
    } 
    else 
    #endif
    // check for any regular tasks
    if (index > IDLE_TASK_PRIORITY) {
        exit_idle_task();
        // no boosted tasks; scheduled based on priority now
        // if highest priority task is of current priority then just schedule the next task in the same bucket
        if (next_task_to_run != nullptr && index == next_task_to_run->priority && next_task_to_run->state == READY) {
            node_t<tcb_t>* next_node = next_task_to_run->state_node.get_next();
            if (next_node->is_sentinel()) {
                next_node = ready_tasks[index].get_next();
            }
            next_task_to_run = next_node->get_owner();
        }
        // schedule the task of highest priority
        else {
            next_task_to_run = ready_tasks[index].get_next()->get_owner();
        }
    } else {
        next_task_to_run = idle_task_handle;
        enter_idle_task();
    }
}

uint64_t scheduler_t::get_current_tick() {
    return current_tick;
}

const tcb_t* scheduler_t::get_running_task() {
    return scheduler_t::running_task;
}

void scheduler_t::rtos_task_yield() {
    // choose the next task
    scheduler_t::select_next_task();
    // triggering a pendsv interrupt; automatically cleared upon entering PendSV_Handler()
    if (scheduler_t::next_task_to_run != scheduler_t::running_task) {
        SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
    }
}

void scheduler_t::_rtos_task_resume(tcb_t* task) {
    if (task == nullptr) {return;}
    task->unlink_state_node();
    make_ready(task);
}

inline bool available_blocking_task(node_t<tcb_t>* blocking_tasks_head) {
    return scheduler_t::get_current_tick() >= blocking_tasks_head->get_owner()->wake_up_tick;
}

inline bool available_mutex_task(tcb_t* running_task, node_t<tcb_t>* blocking_tasks_head) {
    return (
        running_task->active_mutex && (blocking_tasks_head->get_owner()->condition() || 
        scheduler_t::get_current_tick() >= blocking_tasks_head->get_owner()->mutex_deadline)
    );
}

void SysTick_Handler(void) {
    // increment the current tick
    scheduler_t::current_tick++;
    if (scheduler_t::running_task == nullptr) {
        return;
    }
    // if a boosted task is currently running and its timeslice has expired then unschedule it
    #if BOOSTING_ENABLED
    if (
        scheduler_t::running_task->is_boosted() &&
        scheduler_t::current_tick - scheduler_t::running_task->last_tick_scheduled >= BOOSTED_TIMESLICE
    ) {
        scheduler_t::running_task->unlink_boosted_node();
        scheduler_t::boosted_count--;
    }
    #endif
    // wake up sleeping tasks waiting for a time based deadline that has elapsed
    node_t<tcb_t>* blocking_tasks_head = scheduler_t::blocking_tasks.get_next();
    if (
        !scheduler_t::blocking_tasks.is_empty() && 
        scheduler_t::get_current_tick() >= blocking_tasks_head->get_owner()->wake_up_tick
    ) {
        while (!blocking_tasks_head->is_sentinel()) {
            node_t<tcb_t>* next = blocking_tasks_head->get_next();
            if (
                available_blocking_task(blocking_tasks_head) ||
                available_mutex_task(scheduler_t::running_task, blocking_tasks_head)
            ) {
                scheduler_t::_rtos_task_resume(blocking_tasks_head->get_owner());
            }
            blocking_tasks_head = next;
        }
    }
    // wake up sleeping tasks waiting for a boolean predicate that is now true
    node_t<tcb_t>* blocking_condition_tasks_head = scheduler_t::blocking_condition_tasks.get_next();
    while (!blocking_condition_tasks_head->is_sentinel()) {
        node_t<tcb_t>* next = blocking_condition_tasks_head->get_next();
        if (blocking_condition_tasks_head->get_owner()->condition()) {
            scheduler_t::_rtos_task_resume(blocking_condition_tasks_head->get_owner());
        }
        blocking_condition_tasks_head = next;
    }
    #if BOOSTING_ENABLED
    // update boosted list
    scheduler_t::process_starvation_deadlines();
    #endif
    // yield control
    scheduler_t::rtos_task_yield();
}

// need C linkage to avoid C++ name mangling so we can branch to this function from PendSV_Handler easily
// task dispatch function
extern "C" uint32_t* pendsv_switch_context(uint32_t* psp) {
    // save the outgoing task's SP by setting current_task.stack.sp = psp
    scheduler_t::running_task->stack.set_sp(reinterpret_cast<uint8_t*>(psp));
    // snapshot the DWT free running timer right after the task gets swapped out and freeze exec_ticks
    uint32_t now = get_exec_timer_ticks();
    // accumulating cycles consumed since the task was last scheduled
    scheduler_t::running_task->exec_ticks = now - scheduler_t::running_task->exec_time_last; 
    // recompute the starvation deadline before exiting out of the task 
    // if the task is ready, boostable, and is not being immediately re-scheduled 
    #if BOOSTING_ENABLED
    if (
        scheduler_t::running_task != scheduler_t::next_task_to_run &&
        scheduler_t::running_task->is_boostable() &&
        scheduler_t::running_task->state == READY &&
        !scheduler_t::running_task->is_boosted()
    ) {
        scheduler_t::compute_starvation_deadline(scheduler_t::running_task);
    }
    #endif
    scheduler_t::running_task = scheduler_t::next_task_to_run;
    // cancel starvation deadline once the task begins running
    #if BOOSTING_ENABLED
    if (scheduler_t::running_task->is_boostable()) {
        scheduler_t::cancel_starvation_deadline(scheduler_t::running_task);
    }
    #endif
    // snapshot the DWT free running timer right when the task gets scheduled
    now = get_exec_timer_ticks();
    scheduler_t::running_task->last_tick_scheduled = scheduler_t::get_current_tick();
    scheduler_t::running_task->exec_time_last = now;
    // update the exec timer value for the running task
    // return the incoming task's SP value so we can set PSP to it
    return reinterpret_cast<uint32_t*>(scheduler_t::running_task->stack.get_sp());
}

__attribute__((naked)) void PendSV_Handler(void) {
    // save cpu execution state onto outgoing task's stack
    // update running task
    // load incoming task's stored register values into the cpu registers
    // exit out of this handler
    // before this handler runs, the special registers are automatically saved so we don't need to save them ourselves
    // this handler is executing in handler mode, so it defaults to using the MSP, but for saving register values we need to override that and store them on the process' stack which is why we use STMDB and not ordinary PUSH
    __asm__(
        "MRS R0, PSP \n" // storing the top of the outgoing task's stack value (i.e the current PSP value) into R0
        "STMDB R0!, {R4-R11} \n" // storing the general purpose registers (do not get automatically saved) after R0
        "PUSH {LR} \n" // storing the link register (containing EXC_RETURN) onto MSP so we can return out of this function after we overwrite LR with pendsv_switch_context; otherwise we lose LR and get stuck in PendSV_Handler even once its done!
        "BL pendsv_switch_context \n" // branching to the helper function (taking R0 as first arg by default), but CPU is still in handler mode because we're calling it from the handler function
        "POP {LR} \n" // restoring LR i.e. setting it back to what it was before which is EXC_RETURN; now we're able to use BX LR to get out of PendSV_Handler
        "LDMIA R0!, {R4-R11} \n" // the R4-11 register values need to be set to the values saved on the incoming task's stack
        "MSR PSP, R0 \n" // setting PSP to R0 which stores the top of the stack (from pendsv_switch_context) for the incoming task
        "BX LR \n" // finished the context switch!
    );
}

