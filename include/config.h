#ifndef CONFIG_H
#define CONFIG_H

#if !defined(__ARM_ARCH_PROFILE) || (__ARM_ARCH_PROFILE != 'M')
#error "This library must be linked against a Cortex-M target (__ARM_ARCH_PROFILE == 'M')"
#endif

#define MAX_TASKS 32
#define MAX_PRIORITY (MAX_TASKS - 1)
// the idle task is the only one with priority 0
#define IDLE_TASK_PRIORITY 0
#define MIN_PRIORITY 1

#ifndef STACK_POOL_SIZE
#define STACK_POOL_SIZE 40000
#endif

#if (STACK_POOL_SIZE % 8) != 0
#error "STACK_POOL_SIZE must be 8-byte aligned!"
#endif

#ifndef MIN_TASK_SIZE
#define MIN_TASK_SIZE 256U
#endif

#ifndef BOOSTING_ENABLED
#define BOOSTING_ENABLED 1
#endif

#ifndef MAX_BOOSTED_TASKS
#define MAX_BOOSTED_TASKS 5
#endif

#ifndef CRITICAL_TASKS_ENABLED
#define CRITICAL_TASKS_ENABLED 1
#endif

#ifndef MAX_CRITICAL_TASKS
#define MAX_CRITICAL_TASKS 2
#endif

#ifndef MIN_STARVATION_PERIOD
#define MIN_STARVATION_PERIOD 10
#endif

#ifndef BOOSTED_TIMESLICE
#define BOOSTED_TIMESLICE 5
#endif

#endif
