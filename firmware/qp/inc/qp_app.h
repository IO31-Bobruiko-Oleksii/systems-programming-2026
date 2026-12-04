#ifndef QP_APP_H
#define QP_APP_H

#include <stdbool.h>
#include <stdint.h>
#include "qpc.h"
#include "perf.h"
#include "plat_status.h"
#include "qp_boot.h"

#ifdef QPF_TICK_HZ
#define BSP_TICK_HZ           QPF_TICK_HZ
#else
#define BSP_TICK_HZ           1000U
#endif
#if defined(QPF_MUTEX) && !defined(QPF_BUSCLI)
#define QPF_BUSCLI            1
#endif
#define BSP_MS_TO_TICKS(ms_)  ((((uint32_t)(ms_)) * BSP_TICK_HZ + 999U) / 1000U)

extern QActive * const AO_Sensor;
extern QActive * const AO_Controller;
extern QActive * const AO_Bus;
extern QActive * const AO_Uart;
extern QActive * const AO_Console;
extern QActive * const AO_Logger;
extern QActive * const AO_Capture;

void Sensor_ctor(void);
void Controller_ctor(void);
void Bus_ctor(void);
void Uart_ctor(void);
void Console_ctor(void);
void Logger_ctor(void);
void Capture_ctor(void);

bool Uart_say(QActive *done_to, const char *fmt, ...);
bool Uart_sayBad(QActive *done_to, const char *fmt, ...);
bool Uart_sayLast(QActive *done_to, const char *fmt, ...);
bool Uart_sayFail(QActive *done_to, const char *fmt, ...);
bool Uart_sayEx(QActive *done_to, uint8_t last, uint8_t ok, const char *fmt, ...);

bool Uart_failReason(QActive *done_to, const char *cmd, const char *why);
bool Uart_failStatus(QActive *done_to, const char *cmd, int status);
bool Uart_failStep(QActive *done_to, const char *cmd, const char *step, int status);

typedef enum {
    STAT_SENSE, STAT_TRACK, STAT_LATE, STAT_PERIOD, STAT_CMD, STAT_LOGFLUSH, STAT_STOW,
#ifdef QPF_BUSCLI
    STAT_BUSWAIT,
#endif
    STAT_N
} bsp_stat_t;

typedef enum {
    CNT_RX_BYTES, CNT_RX_ERRORS, CNT_MISSED, CNT_PRINT_DROPPED, CNT_LOG_DROPPED, CNT_N
} bsp_count_t;

void     bsp_meter_add(bsp_stat_t id, uint32_t cycles);
void     bsp_meter_get(bsp_stat_t id, perf_stat_t *out);
void     bsp_meter_reset(void);
void     bsp_count_add(bsp_count_t id, uint32_t n);
uint32_t bsp_count_get(bsp_count_t id);

#ifdef QPF_MUTEX
void bsp_bus_lock(void);
void bsp_bus_unlock(void);
#endif
#ifdef QPF_FAULTS
void bsp_fault_isr(uint16_t n, uint8_t x);
#endif
#ifdef QPF_HOG
void bsp_hog_kick(void);
#define QPF_HOG_KICK() bsp_hog_kick()
#else
#define QPF_HOG_KICK() ((void)0)
#endif

uint32_t bsp_ms(void);
uint32_t bsp_window_ms(void);

void bsp_load_snapshot(uint32_t *window_ms, uint32_t *busy_ms, uint32_t *load_pm);

plat_status_t bsp_rx_start(void);
plat_status_t bsp_btn_start(void);
void          bsp_rx_ack(void);
void          bsp_btn_ack(void);

#define BSP_MAX_TASKS  8U

typedef struct {
    uint32_t run[BSP_MAX_TASKS];
    uint32_t window;
    uint32_t ticks;
    uint32_t switches;
} bsp_task_snap_t;

typedef struct {
    const char *name;
    uint32_t    prio;
    uint32_t    run_us;
    uint32_t    cpu_pm;
    uint32_t    stack;
    uint32_t    peak;
} bsp_task_row_t;

typedef struct {
    const char *kind;
    const char *name;
    const char *label;
    uint32_t    val;
    uint32_t    len;
} bsp_qrow_t;

unsigned bsp_qstat_count(void);
void     bsp_qstat_row(unsigned i, bsp_qrow_t *r);
void     bsp_defer_register(const char *name, const QEQueue *q);

unsigned bsp_task_count(void);
void     bsp_task_snapshot(bsp_task_snap_t *s);
void     bsp_task_row(unsigned i, const bsp_task_snap_t *s, bsp_task_row_t *row);

#endif /* QP_APP_H */
