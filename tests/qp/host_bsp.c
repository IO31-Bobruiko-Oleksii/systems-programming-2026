#define QP_IMPL
#include <stdint.h>
#include <string.h>
#include "qpc.h"
#include "events.h"
#include "fake_button.h"
#include "fake_time.h"
#include "fake_uart.h"
#include "host_bsp.h"
#include "plat_button.h"
#include "plat_uart.h"
#include "qp_app.h"
#include "signals.h"

extern QActive * QActive_registry_[QF_MAX_ACTIVE + 1U];
extern QPSet QF_readySet_;

#define QLEN_SENSOR      8U
#define QLEN_CONTROLLER  16U
#define QLEN_BUS         8U
#define QLEN_UART        8U
#define QLEN_CONSOLE     16U
#define QLEN_LOGGER      16U
#define QLEN_CAPTURE     8U

typedef struct { uint8_t b[POOL0_BYTES]; } Pool0Block;
typedef struct { uint8_t b[POOL1_BYTES]; } Pool1Block;
typedef struct { uint8_t b[POOL2_BYTES]; } Pool2Block;

static QF_MPOOL_EL(Pool0Block) l_pool0[POOL0_BLOCKS];
static QF_MPOOL_EL(Pool1Block) l_pool1[POOL1_BLOCKS];
static QF_MPOOL_EL(Pool2Block) l_pool2[POOL2_BLOCKS];
static QSubscrList l_subscrSto[MAX_PUB_SIG];
static QEvtPtr l_qSensor[QLEN_SENSOR];
static QEvtPtr l_qController[QLEN_CONTROLLER];
static QEvtPtr l_qBus[QLEN_BUS];
static QEvtPtr l_qUart[QLEN_UART];
static QEvtPtr l_qConsole[QLEN_CONSOLE];
static QEvtPtr l_qLogger[QLEN_LOGGER];
static QEvtPtr l_qCapture[QLEN_CAPTURE];

static const QEvt l_btnEdge = QEVT_INITIALIZER(BTN_EDGE_SIG);
static const QEvt l_rxNotify = QEVT_INITIALIZER(RX_NOTIFY_SIG);
static uint8_t l_btnPending;
static uint8_t l_rxPending;

static perf_stat_t l_stat[STAT_N];
static uint32_t l_count[CNT_N];
static const char * const l_statName[STAT_N] = {
    "sense", "track", "late", "period", "cmd", "logflush", "stow"
};
static uint32_t l_now_cycles;
static uint32_t l_now_ms;
static uint32_t l_window_start_ms;

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

Q_NORETURN Q_onError(char const * const module, int_t const id)
{
    printf("    FATAL QP error module=%s id=%d\n", module, (int)id);
    fflush(stdout);
    _exit(99);
}

void QF_onClockTick(void) {}
void QF_onStartup(void) {}
void QF_onCleanup(void) {}

void bsp_meter_add(bsp_stat_t id, uint32_t cycles) { perf_stat_add(&l_stat[id], cycles); }
void bsp_meter_get(bsp_stat_t id, perf_stat_t *out) { *out = l_stat[id]; }
void bsp_count_add(bsp_count_t id, uint32_t n) { l_count[id] += n; }
uint32_t bsp_count_get(bsp_count_t id) { return l_count[id]; }

void bsp_meter_reset(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)STAT_N; i++) {
        perf_stat_init(&l_stat[i], l_statName[i]);
    }
    for (i = 0U; i < (unsigned)CNT_N; i++) {
        l_count[i] = 0U;
    }
    l_window_start_ms = l_now_ms;
    plat_uart_rx_reset_stats();
}

uint32_t bsp_ms(void) { return l_now_ms; }
uint32_t bsp_window_ms(void) { return l_now_ms - l_window_start_ms; }

void bsp_load_snapshot(uint32_t *window_ms, uint32_t *busy_ms, uint32_t *load_pm)
{
    *window_ms = bsp_window_ms();
    *busy_ms = *window_ms / 4U;
    *load_pm = (*window_ms != 0U) ? 250U : 0U;
}

unsigned bsp_task_count(void) { return 8U; }

void bsp_task_snapshot(bsp_task_snap_t *s)
{
    memset(s, 0, sizeof *s);
    s->window = 1000U;
    s->ticks = l_now_ms - l_window_start_ms;
    s->switches = 7U;
}

void bsp_task_row(unsigned i, const bsp_task_snap_t *s, bsp_task_row_t *row)
{
    static const char * const names[8] = { "Sensor", "Control", "Bus", "Uart", "Logger", "Capture",
                                           "Console", "IDLE" };
    static const uint8_t prios[8] = { 7U, 6U, 5U, 4U, 2U, 1U, 3U, 0U };

    (void)s;
    row->name = names[i];
    row->prio = prios[i];
    row->run_us = 100U * i;
    row->cpu_pm = 10U * i;
    row->stack = 512U;
    row->peak = 128U;
}

void plat_uart_set_rx_notify(void (*cb)(void)) { (void)cb; }

plat_status_t bsp_btn_start(void) { return plat_button_init(); }
plat_status_t bsp_rx_start(void) { return plat_uart_rx_start(); }
void bsp_btn_ack(void) { l_btnPending = 0U; }
void bsp_rx_ack(void) { l_rxPending = 0U; }

#define HOST_MAX_DEFER   4U
#define HOST_POOLS       3U

typedef struct {
    const char *name;
    uint8_t     prio;
    uint8_t     qlen;
} host_q_t;

typedef struct {
    const char    *name;
    const QEQueue *q;
} host_defer_t;

static host_q_t     l_hq[QF_MAX_ACTIVE];
static unsigned     l_nhq;
static host_defer_t l_hdefer[HOST_MAX_DEFER];
static unsigned     l_nhdefer;

void bsp_defer_register(const char *name, const QEQueue *q)
{
    l_hdefer[l_nhdefer].name = name;
    l_hdefer[l_nhdefer].q = q;
    l_nhdefer++;
}

unsigned bsp_qstat_count(void)
{
    return l_nhq + l_nhdefer + HOST_POOLS;
}

void bsp_qstat_row(unsigned i, bsp_qrow_t *r)
{
    static const uint8_t pool_len[HOST_POOLS] = { POOL0_BLOCKS, POOL1_BLOCKS, POOL2_BLOCKS };

    r->label = "min_free";
    if (i < l_nhq) {
        r->kind = "QUEUE";
        r->name = l_hq[i].name;
        r->label = "max_used";
        r->val = (uint32_t)l_hq[i].qlen + 1U - (uint32_t)QActive_getQueueMin(l_hq[i].prio);
        r->len = l_hq[i].qlen;
    } else if (i < l_nhq + l_nhdefer) {
        const host_defer_t *d = &l_hdefer[i - l_nhq];

        r->kind = "DEFER";
        r->name = d->name;
        r->val = d->q->nMin;
        r->len = (uint32_t)d->q->end + 1U;
    } else {
        unsigned p = i - l_nhq - l_nhdefer;

        r->kind = "POOL";
        r->name = &"1\0002\0003"[p * 2U];
        r->val = QF_getPoolMin(p + 1U);
        r->len = pool_len[p];
    }
}

static void start_ao(QActive *ao, const char *name, uint8_t prio, QEvtPtr *q, size_t qlen)
{
    l_hq[l_nhq].name = name;
    l_hq[l_nhq].prio = prio;
    l_hq[l_nhq].qlen = (uint8_t)qlen;
    l_nhq++;
    QActive_start(ao, prio, q, qlen, (void *)0, 0U, (void *)0);
}

void host_start(void)
{
    fake_time_set_hz(HOST_HZ);
    fake_time_set_step(1U);
    l_now_cycles = 3U * HOST_PER_MS;
    fake_time_set(l_now_cycles);
    l_now_ms = 0U;
    l_window_start_ms = 0U;
    l_nhq = 0U;
    l_nhdefer = 0U;
    QF_init();
    bsp_meter_reset();
    QF_poolInit(l_pool0, sizeof l_pool0, sizeof l_pool0[0]);
    QF_poolInit(l_pool1, sizeof l_pool1, sizeof l_pool1[0]);
    QF_poolInit(l_pool2, sizeof l_pool2, sizeof l_pool2[0]);
    QActive_psInit(l_subscrSto, Q_DIM(l_subscrSto));
    Sensor_ctor();
    Controller_ctor();
    Bus_ctor();
    Uart_ctor();
    Console_ctor();
    Logger_ctor();
    Capture_ctor();
    start_ao(AO_Sensor, "Sensor", 7U, l_qSensor, Q_DIM(l_qSensor));
    start_ao(AO_Controller, "Control", 6U, l_qController, Q_DIM(l_qController));
    start_ao(AO_Bus, "Bus", 5U, l_qBus, Q_DIM(l_qBus));
    start_ao(AO_Uart, "Uart", 4U, l_qUart, Q_DIM(l_qUart));
    start_ao(AO_Logger, "Logger", 2U, l_qLogger, Q_DIM(l_qLogger));
    start_ao(AO_Capture, "Capture", 1U, l_qCapture, Q_DIM(l_qCapture));
    start_ao(AO_Console, "Console", 3U, l_qConsole, Q_DIM(l_qConsole));
}

void host_run(void)
{
    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    while (QPSet_notEmpty(&QF_readySet_)) {
        uint_fast8_t p = QPSet_findMax(&QF_readySet_);
        QActive *a = QActive_registry_[p];

        QF_CRIT_EXIT();
        {
            QEvt const * const e = QActive_get_(a);

            QASM_DISPATCH(a, e, a->prio);
            QF_gc(e);
        }
        QF_CRIT_ENTRY();
        if (a->eQueue.frontEvt.e == (QEvt *)0) {
            QPSet_remove(&QF_readySet_, p);
        }
    }
    QF_CRIT_EXIT();
}

void host_advance_ms(uint32_t ms)
{
    uint32_t i;

    for (i = 0U; i < ms; i++) {
        l_now_cycles += HOST_PER_MS;
        l_now_ms++;
        fake_time_set(l_now_cycles);
        QTIMEEVT_TICK_X(0U, (void *)0);
        host_run();
    }
}

uint32_t host_now_cycles(void) { return l_now_cycles; }

void host_type(const char *text)
{
    fake_uart_feed(text);
    if ((strchr(text, '\r') != (char *)0 || strchr(text, '\n') != (char *)0) && l_rxPending == 0U) {
        l_rxPending = 1U;
        QACTIVE_POST(AO_Console, &l_rxNotify, (void *)0);
    }
    host_run();
}

void host_press_button(void)
{
    fake_button_press(l_now_cycles);
    if (l_btnPending == 0U) {
        l_btnPending = 1U;
        QACTIVE_POST(AO_Controller, &l_btnEdge, (void *)0);
    }
    host_run();
}

unsigned host_pool_min(unsigned pool)
{
    return (unsigned)QF_getPoolMin((uint_fast8_t)(pool + 1U));
}
