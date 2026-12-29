#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "config.h"
#include "node.h"
#include <bitset>
#include <stdint.h>

extern "C" void SysTick_Handler();
extern "C" void PendSV_Handler();
extern "C" uint32_t* pendsv_switch_context(uint32_t* psp);
extern volatile bool wake_up;
class tcb_t;
class task_handle_t;
class rtos_task_t;
class rtos_mutex_t; 
enum class timer_mode_t : bool;
class timer_base_t;
template <timer_mode_t mode, uint32_t duration>
class wall_timer_t;

void idle_task(void* params);

class scheduler_t {
private:
    // ensuring only friend classes can inherit from scheduler_t
    scheduler_t() noexcept;
    static scheduler_t instance;

protected:
    // ready_tasks is a static array of lists where each index corresponds to a priority level
    // and each list contains tasks that are ready to run at that priority level
    static node_t<tcb_t> ready_tasks[MAX_PRIORITY + 1];
    // ready_tasks_bitmap is a static bitset that tracks which priority levels have ready tasks
    // we will use this bitmap to quickly find the highest priority ready task to run
    static std::bitset<MAX_PRIORITY + 1> ready_tasks_bitmap;
    // blocking and suspended tasks don't need an array of lists because they're not meant to be sorted by priority
    // so we can just use a single list for each and insert elements based on wake up time for blocking tasks
    // and insertion order for suspended tasks
    static node_t<tcb_t> blocking_tasks;
    static node_t<tcb_t> blocking_condition_tasks;
    static node_t<tcb_t> suspended_tasks;
    static node_t<tcb_t> starvation_tasks;
    template <timer_mode_t mode, uint32_t duration>
    static node_t<wall_timer_t<mode, duration>> wall_timers;
    #if BOOSTING_ENABLED
    // doubly LL with sentinel nodes to track boostable tasks that are starved
    static node_t<tcb_t> boosted_tasks;
    #endif
    #if CRITICAL_TASKS_ENABLED
    static node_t<tcb_t> critical_tasks;
    #endif
    // running_task is a pointer to the currently running task
    // and next_task_to_run is a pointer to the next task that will be scheduled to run
    static tcb_t* running_task;
    static tcb_t* next_task_to_run;
    static tcb_t* idle_task_handle;
    static uint64_t current_tick;
    static bool scheduler_started;
    // preemptive scheduling + round robin for boosted and equal priority tasks
    static void select_next_task();
    static void _rtos_task_resume(tcb_t*);
    static void make_ready(tcb_t* task) noexcept;
    static void compute_starvation_deadline(tcb_t* task) noexcept;
    static void cancel_starvation_deadline(tcb_t* task) noexcept;
    static void process_starvation_deadlines() noexcept;
    static void update_boosted_list(node_t<tcb_t>* head) noexcept;
    // tcb_t can see the private members of scheduler_t so it can access the ready_tasks array and bitmap
    // but other classes shouldn't be able to see the private members of scheduler_t 
    friend class tcb_t;
    friend class rtos_task_t;
    friend class rtos_mutex_t;
    template <timer_mode_t mode, uint32_t duration>
    friend class wall_timer_t;
    template<uint32_t N>
    friend class sempahore_base_t;
    friend void SysTick_Handler();
    friend void PendSV_Handler();
    static int find_highest_priority_ready_tasks();
    friend uint32_t* pendsv_switch_context(uint32_t*);
    friend void idle_task(void*);

public:
    // scheduler start should be called after all tasks have been created and the scheduler is ready to start running tasks
    // and should create the idle task and start the first task in the ready_tasks array of highest priority
    static bool scheduler_start();
    static uint64_t get_current_tick();
    static void rtos_task_yield();
    static const tcb_t* get_running_task();
    #if BOOSTING_ENABLED
    static uint8_t boosted_count;
    #endif
};

#endif
