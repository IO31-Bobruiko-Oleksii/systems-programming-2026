#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

extern uint32_t plat_time_cycles(void);
extern void bsp_trace_switched_in(void);
#ifdef QPF_TRACEPINS
extern void bsp_trace_prio(unsigned prio);
#endif
extern void bsp_trace_queue_rx(const void *q, unsigned n);

#ifndef RTOS_TICK_HZ
#define RTOS_TICK_HZ     1000
#endif
#ifndef RTOS_STACK_CHECK
#define RTOS_STACK_CHECK 2
#endif

#define configENABLE_MPU                        0
#define configENABLE_FPU                        0
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1

#define configUSE_PREEMPTION                    1
#define configUSE_TIME_SLICING                  0
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configIDLE_SHOULD_YIELD                 0
#define configUSE_16_BIT_TICKS                  0
#define configCPU_CLOCK_HZ                      (12000000UL)
#define configTICK_RATE_HZ                      ((TickType_t)RTOS_TICK_HZ)
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                ((uint16_t)64)
#define configSTACK_DEPTH_TYPE                  uint32_t
#define configMAX_TASK_NAME_LEN                 8

#ifdef QPF_MUTEX
#define configUSE_MUTEXES                       1
#else
#define configUSE_MUTEXES                       0
#endif
#define configUSE_RECURSIVE_MUTEXES             0
#define configUSE_COUNTING_SEMAPHORES           0
#define configUSE_TASK_NOTIFICATIONS            0
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   1
#define configQUEUE_REGISTRY_SIZE               0
#define configUSE_TIMERS                        0

#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0
#define configUSE_NEWLIB_REENTRANT              0

#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     1
#define configUSE_MALLOC_FAILED_HOOK            0
#define configCHECK_FOR_STACK_OVERFLOW          RTOS_STACK_CHECK
#define configUSE_TRACE_FACILITY                0
#define configUSE_STATS_FORMATTING_FUNCTIONS    0
#define configGENERATE_RUN_TIME_STATS           1
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() ((void)0)
#define portGET_RUN_TIME_COUNTER_VALUE()        (plat_time_cycles() >> 4)
#define configASSERT(x)                         ((void)0)

#ifdef QPF_TRACEPINS
#define traceTASK_SWITCHED_IN()                 bsp_trace_prio((unsigned)pxCurrentTCB->uxPriority)
#else
#define traceTASK_SWITCHED_IN()                 bsp_trace_switched_in()
#endif
#define traceQUEUE_RECEIVE(pxQueue)             bsp_trace_queue_rx((pxQueue), (unsigned)(pxQueue)->uxMessagesWaiting)
#if defined(QPF_HOG) || defined(QPF_BUS_DELAY_MS) || defined(QPF_BUS_POLL_BLOCK)
#define INCLUDE_vTaskDelay                      1
#else
#define INCLUDE_vTaskDelay                      0
#endif
#define INCLUDE_xTaskDelayUntil                 0
#define INCLUDE_vTaskDelete                     0
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_uxTaskPriorityGet               0
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_xTaskGetSchedulerState          1

#define SysTick_Handler                         xPortSysTickHandler

#endif /* FREERTOS_CONFIG_H */