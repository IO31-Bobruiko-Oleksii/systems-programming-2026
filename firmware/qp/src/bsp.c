#include <stdint.h>
#include <string.h>
#include "qpc.h"
#include "events.h"
#include "fmt.h"
#include "perf.h"
#include "plat_button.h"
#include "plat_probe.h"
#include "plat_time.h"
#include "plat_uart.h"
#include "qp_app.h"
#include "signals.h"
#if defined(QPF_MUTEX) || defined(QPF_HOG)
#include "semphr.h"
#endif
#ifdef QPF_HOG
#include "task.h"
#endif

void xPortSysTickHandler(void);

Q_DEFINE_THIS_MODULE("bsp")

#define EOL                 "\r\n"
#define IDLE_STACK_WORDS    configMINIMAL_STACK_SIZE
#define RUNTIME_SHIFT       4U
#define RUNTIME_MASK        (0xFFFFFFFFUL >> RUNTIME_SHIFT)

#define PRIO_SENSOR         7U
#define PRIO_CONTROLLER     6U
#define PRIO_BUS            5U
#define PRIO_UART           4U
#define PRIO_CONSOLE        3U
#define PRIO_LOGGER         2U
#define PRIO_CAPTURE        1U

#define QLEN_SENSOR         8U
#define QLEN_CONTROLLER     16U
#define QLEN_BUS            8U
#define QLEN_UART           8U
#define QLEN_CONSOLE        16U
#define QLEN_LOGGER         16U
#define QLEN_CAPTURE        8U
#define WORDS_SENSOR        128U
#define WORDS_CONTROLLER    136U
#define WORDS_BUS           124U
#define WORDS_UART          100U
#ifdef QPF_WORDS_CONSOLE
#define WORDS_CONSOLE       QPF_WORDS_CONSOLE
#else
#define WORDS_CONSOLE       216U
#endif
#define WORDS_LOGGER        136U
#define WORDS_CAPTURE       116U

Q_ASSERT_STATIC(BSP_TICK_HZ == (uint32_t)configTICK_RATE_HZ);

typedef struct { uint8_t b[POOL0_BYTES]; } Pool0Block;
typedef struct { uint8_t b[POOL1_BYTES]; } Pool1Block;
typedef struct { uint8_t b[POOL2_BYTES]; } Pool2Block;

static QF_MPOOL_EL(Pool0Block) l_pool0[POOL0_BLOCKS];
static QF_MPOOL_EL(Pool1Block) l_pool1[POOL1_BLOCKS];
static QF_MPOOL_EL(Pool2Block) l_pool2[POOL2_BLOCKS];
static QSubscrList     l_subscrSto[MAX_PUB_SIG];

static QEvtPtr         l_qSensor[QLEN_SENSOR];
static QEvtPtr         l_qController[QLEN_CONTROLLER];
static QEvtPtr         l_qBus[QLEN_BUS];
static QEvtPtr         l_qUart[QLEN_UART];
static QEvtPtr         l_qConsole[QLEN_CONSOLE];
static QEvtPtr         l_qLogger[QLEN_LOGGER];
static QEvtPtr         l_qCapture[QLEN_CAPTURE];
static StackType_t     l_stkSensor[WORDS_SENSOR];
static StackType_t     l_stkController[WORDS_CONTROLLER];
static StackType_t     l_stkBus[WORDS_BUS];
static StackType_t     l_stkUart[WORDS_UART];
static StackType_t     l_stkConsole[WORDS_CONSOLE];
static StackType_t     l_stkLogger[WORDS_LOGGER];
static StackType_t     l_stkCapture[WORDS_CAPTURE];

static StaticTask_t    l_idleTcb;
static StackType_t     l_idleStack[IDLE_STACK_WORDS];

static const QEvt      l_btnEdge = QEVT_INITIALIZER(BTN_EDGE_SIG);
static const QEvt      l_rxNotify = QEVT_INITIALIZER(RX_NOTIFY_SIG);
static volatile uint8_t l_btnPending;
static volatile uint8_t l_rxPending;
static volatile uint32_t l_rxSeq;
static uint32_t        l_rxSeen;

typedef struct {
    QActive    *ao;
    const char *name;
    uint16_t    bytes;
    uint8_t     prio;
    uint8_t     qlen;
} bsp_task_t;

typedef struct {
    const char    *name;
    const QEQueue *q;
} bsp_defer_t;

#define BSP_MAX_DEFER       4U
#define BSP_POOLS           3U

static bsp_task_t      l_tasks[BSP_MAX_TASKS - 1U];
static unsigned        l_ntasks;
static const void    *l_qHandle[BSP_MAX_TASKS - 1U];
static uint8_t         l_qMax[BSP_MAX_TASKS - 1U];
static bsp_defer_t     l_defer[BSP_MAX_DEFER];
static unsigned        l_ndefer;
static uint32_t        l_baseRun[BSP_MAX_TASKS];
static uint32_t        l_baseRt;
static uint32_t        l_baseTicks;
static uint32_t        l_baseSwitches;
static volatile uint32_t l_switches;

static const char * const l_statName[STAT_N] = {
    "sense", "track", "late", "period", "cmd", "logflush", "stow"
#ifdef QPF_BUSCLI
    , "buswait"
#endif
};
static perf_stat_t     l_stat[STAT_N];
static uint32_t        l_count[CNT_N];
#ifdef QPF_FAULTS
static volatile uint16_t l_isrBurst;
static volatile uint8_t  l_isrX;
#endif

Q_NORETURN Q_onError(char const * const module, int_t const id)
{
    char buf[56];
    int n = fmt_snprintf(buf, sizeof buf, "FATAL QP error module=%s id=%d" EOL, module, (int)id);

    portDISABLE_INTERRUPTS();
    if (n > 0) {
        plat_uart_panic_write((const uint8_t *)buf, (size_t)n);
    }
    for (;;) {
    }
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    char buf[48];
    int n = fmt_snprintf(buf, sizeof buf, "FATAL stack overflow in %s" EOL, name);

    (void)task;
    portDISABLE_INTERRUPTS();
    if (n > 0) {
        plat_uart_panic_write((const uint8_t *)buf, (size_t)n);
    }
    for (;;) {
    }
}

void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack, uint32_t *words)
{
    *tcb = &l_idleTcb;
    *stack = l_idleStack;
    *words = IDLE_STACK_WORDS;
}

void vApplicationTickHook(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t seq = l_rxSeq;

    QTIMEEVT_TICK_FROM_ISR(0U, &woken, (void *)0);
    if (seq != l_rxSeen) {
        l_rxSeen = seq;
        if (l_rxPending == 0U) {
            l_rxPending = 1U;
            QACTIVE_POST_FROM_ISR(AO_Console, &l_rxNotify, &woken, (void *)0);
        }
    }
#ifdef QPF_FAULTS
    if (l_isrBurst != 0U) {
        static const QEvt f = QEVT_INITIALIZER(LOGGER_POLL_SIG);
        uint16_t n = l_isrBurst;

        l_isrBurst = 0U;
        while (n-- != 0U) {
            if (l_isrX == 0U) {
                QACTIVE_POST_FROM_ISR(AO_Logger, &f, &woken, (void *)0);
            } else if (!QACTIVE_POST_X_FROM_ISR(AO_Logger, &f, 2U, &woken, (void *)0)) {
                l_count[CNT_LOG_DROPPED]++;
            }
        }
    }
#endif
    portYIELD_FROM_ISR(woken);
}

#ifdef QPF_FAULTS
void bsp_fault_isr(uint16_t n, uint8_t x)
{
    l_isrX = x;
    l_isrBurst = n;
}
#endif

void bsp_trace_switched_in(void)
{
    l_switches++;
    if (xTaskGetCurrentTaskHandle() == xTaskGetIdleTaskHandle()) {
        plat_probe_clear(PLAT_PROBE_BUSY);
    } else {
        plat_probe_set(PLAT_PROBE_BUSY);
    }
}

void bsp_trace_queue_rx(const void *q, unsigned n)
{
    unsigned i;

    for (i = 0U; i < l_ntasks; i++) {
        if (l_qHandle[i] == q) {
            if (n > (unsigned)l_qMax[i]) {
                l_qMax[i] = (uint8_t)n;
            }
            break;
        }
    }
}

void qp_systick(void)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
}

#ifdef QPF_MUTEX
static StaticSemaphore_t l_busMtxBuf;
static SemaphoreHandle_t l_busMtx;

void bsp_bus_lock(void)
{
    (void)xSemaphoreTake(l_busMtx, portMAX_DELAY);
}

void bsp_bus_unlock(void)
{
    (void)xSemaphoreGive(l_busMtx);
}
#endif

#ifdef QPF_HOG
#define HOG_WORDS  64U
#ifndef QPF_HOG_MS
#define QPF_HOG_MS         100U
#endif

static StaticTask_t l_hogTcb;
static StackType_t  l_hogStack[HOG_WORDS];
static StaticSemaphore_t l_hogSemBuf;
static SemaphoreHandle_t l_hogSem;

void bsp_hog_kick(void)
{
    (void)xSemaphoreGive(l_hogSem);
}

static void hog_task(void *arg)
{
    const uint32_t n = (plat_time_hz() / 1000U) * QPF_HOG_MS;

    (void)arg;
    for (;;) {
        uint32_t t0;

        (void)xSemaphoreTake(l_hogSem, portMAX_DELAY);
        t0 = plat_time_cycles();
        while ((uint32_t)(plat_time_cycles() - t0) < n) {
        }
    }
}
#endif

void QF_onStartup(void)
{
#ifdef QPF_MUTEX
#if QPF_MUTEX == 2
    l_busMtx = xSemaphoreCreateBinaryStatic(&l_busMtxBuf);
    (void)xSemaphoreGive(l_busMtx);
#else
    l_busMtx = xSemaphoreCreateMutexStatic(&l_busMtxBuf);
#endif
#endif
#ifdef QPF_HOG
    l_hogSem = xSemaphoreCreateBinaryStatic(&l_hogSemBuf);
    (void)xTaskCreateStatic(hog_task, "hog", HOG_WORDS, (void *)0, 4U, l_hogStack, &l_hogTcb);
#endif
}

void QF_onCleanup(void)
{
}

static void btn_notify(void)
{
    BaseType_t woken = pdFALSE;

    if (l_btnPending == 0U) {
        l_btnPending = 1U;
        QACTIVE_POST_FROM_ISR(AO_Controller, &l_btnEdge, &woken, (void *)0);
    }
    portYIELD_FROM_ISR(woken);
}

static void rx_notify(void)
{
    l_rxSeq++;
}

plat_status_t bsp_btn_start(void)
{
    plat_button_set_notify(&btn_notify);
    return plat_button_init();
}

plat_status_t bsp_rx_start(void)
{
    plat_uart_set_rx_notify(&rx_notify);
    return plat_uart_rx_start();
}

void bsp_btn_ack(void)
{
    l_btnPending = 0U;
}

void bsp_rx_ack(void)
{
    l_rxPending = 0U;
}

static uint32_t runtime_now(void)
{
    return plat_time_cycles() >> RUNTIME_SHIFT;
}

static TaskHandle_t handle_of(unsigned i)
{
    return (i < l_ntasks) ? l_tasks[i].ao->thread : xTaskGetIdleTaskHandle();
}

void bsp_meter_add(bsp_stat_t id, uint32_t cycles)
{
    taskENTER_CRITICAL();
    perf_stat_add(&l_stat[id], cycles);
    taskEXIT_CRITICAL();
}

void bsp_meter_get(bsp_stat_t id, perf_stat_t *out)
{
    taskENTER_CRITICAL();
    *out = l_stat[id];
    taskEXIT_CRITICAL();
}

void bsp_count_add(bsp_count_t id, uint32_t n)
{
    taskENTER_CRITICAL();
    l_count[id] += n;
    taskEXIT_CRITICAL();
}

uint32_t bsp_count_get(bsp_count_t id)
{
    return l_count[id];
}

void bsp_meter_reset(void)
{
    unsigned i;

    taskENTER_CRITICAL();
    for (i = 0U; i < (unsigned)STAT_N; i++) {
        perf_stat_init(&l_stat[i], l_statName[i]);
    }
    for (i = 0U; i < (unsigned)CNT_N; i++) {
        l_count[i] = 0U;
    }
    for (i = 0U; i <= l_ntasks; i++) {
        l_baseRun[i] = ulTaskGetRunTimeCounter(handle_of(i));
    }
    l_baseRt = runtime_now();
    l_baseTicks = (uint32_t)xTaskGetTickCount();
    l_baseSwitches = l_switches;
    taskEXIT_CRITICAL();
    plat_uart_rx_reset_stats();
}

uint32_t bsp_ms(void)
{
    return (uint32_t)xTaskGetTickCount();
}

static uint32_t window_rt(void)
{
    return (runtime_now() - l_baseRt) & RUNTIME_MASK;
}

static uint32_t rt_per_ms(void)
{
    return (plat_time_hz() / 1000U) >> RUNTIME_SHIFT;
}

uint32_t bsp_window_ms(void)
{
    return window_rt() / rt_per_ms();
}

void bsp_load_snapshot(uint32_t *window_ms, uint32_t *busy_ms, uint32_t *load_pm)
{
    uint32_t window = window_rt();
    uint32_t idle = ulTaskGetRunTimeCounter(handle_of(l_ntasks)) - l_baseRun[l_ntasks];
    uint32_t busy = (window > idle) ? (window - idle) : 0U;
    uint32_t per_ms = rt_per_ms();
    uint32_t whole = (window / per_ms) * per_ms;

    *window_ms = window / per_ms;
    *busy_ms = busy / per_ms;
    *load_pm = (whole != 0U) ? perf_muldiv(busy, 1000U, whole) : 0U;
    if (*load_pm > 1000U) {
        *load_pm = 1000U;
    }
}

unsigned bsp_task_count(void)
{
    return l_ntasks + 1U;
}

void bsp_task_snapshot(bsp_task_snap_t *s)
{
    unsigned i;

    for (i = 0U; i <= l_ntasks; i++) {
        s->run[i] = ulTaskGetRunTimeCounter(handle_of(i)) - l_baseRun[i];
    }
    s->window = (runtime_now() - l_baseRt) & RUNTIME_MASK;
    s->ticks = (uint32_t)xTaskGetTickCount() - l_baseTicks;
    s->switches = l_switches - l_baseSwitches;
}

void bsp_task_row(unsigned i, const bsp_task_snap_t *s, bsp_task_row_t *row)
{
    uint32_t stack;
    uint32_t hz_us = plat_time_hz() / 1000000U;

    if (i < l_ntasks) {
        row->name = l_tasks[i].name;
        row->prio = l_tasks[i].prio;
        stack = l_tasks[i].bytes;
    } else {
        row->name = "IDLE";
        row->prio = 0U;
        stack = (uint32_t)IDLE_STACK_WORDS * 4U;
    }
    row->stack = stack;
    row->peak = stack - (uint32_t)uxTaskGetStackHighWaterMark(handle_of(i)) * 4U;
    row->run_us = (s->run[i] << RUNTIME_SHIFT) / hz_us;
    row->cpu_pm = perf_muldiv(s->run[i], 1000U, s->window);
}

void bsp_defer_register(const char *name, const QEQueue *q)
{
    l_defer[l_ndefer].name = name;
    l_defer[l_ndefer].q = q;
    l_ndefer++;
}

unsigned bsp_qstat_count(void)
{
    return l_ntasks + l_ndefer + BSP_POOLS;
}

void bsp_qstat_row(unsigned i, bsp_qrow_t *r)
{
    static const uint8_t pool_len[BSP_POOLS] = { POOL0_BLOCKS, POOL1_BLOCKS, POOL2_BLOCKS };

    r->label = "min_free";
    if (i < l_ntasks) {
        r->kind = "QUEUE";
        r->name = l_tasks[i].name;
        r->label = "max_used";
        r->val = l_qMax[i];
        r->len = l_tasks[i].qlen;
    } else if (i < l_ntasks + l_ndefer) {
        const QEQueue *q = l_defer[i - l_ntasks].q;

        r->kind = "DEFER";
        r->name = l_defer[i - l_ntasks].name;
        r->val = q->nMin;
        r->len = (uint32_t)q->end + 1U;
    } else {
        unsigned p = i - l_ntasks - l_ndefer;

        r->kind = "POOL";
        r->name = &"1\0002\0003"[p * 2U];
        r->val = QF_getPoolMin(p + 1U);
        r->len = pool_len[p];
    }
}

static void meter_init(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)STAT_N; i++) {
        perf_stat_init(&l_stat[i], l_statName[i]);
    }
    l_baseRt = runtime_now();
}

static void start_ao(QActive *ao, uint8_t prio, const char *name, QEvtPtr *q, size_t qlen,
                     StackType_t *stk, size_t words)
{
    Q_REQUIRE(l_ntasks < (BSP_MAX_TASKS - 1U));
    l_tasks[l_ntasks].ao = ao;
    l_tasks[l_ntasks].name = name;
    l_tasks[l_ntasks].bytes = (uint16_t)(words * sizeof(StackType_t));
    l_tasks[l_ntasks].prio = prio;
    l_tasks[l_ntasks].qlen = (uint8_t)qlen;
    QActive_setAttr(ao, TASK_NAME_ATTR, name);
    QActive_start(ao, prio, q, qlen, stk, words * sizeof(StackType_t), (void *)0);
    l_qHandle[l_ntasks] = (const void *)ao->eQueue;
    l_ntasks++;
}

#ifdef QP_SDPROBE
void qp_sdprobe(void);
#endif

void qp_start(void)
{
    char buf[64];
    int n;

#ifdef QP_SDPROBE
    qp_sdprobe();
#endif
    plat_probe_init();
    QF_init();
    meter_init();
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

    start_ao(AO_Sensor, PRIO_SENSOR, "Sensor", l_qSensor, Q_DIM(l_qSensor), l_stkSensor,
             Q_DIM(l_stkSensor));
    start_ao(AO_Controller, PRIO_CONTROLLER, "Control", l_qController, Q_DIM(l_qController),
             l_stkController, Q_DIM(l_stkController));
    start_ao(AO_Bus, PRIO_BUS, "Bus", l_qBus, Q_DIM(l_qBus), l_stkBus, Q_DIM(l_stkBus));
    start_ao(AO_Uart, PRIO_UART, "Uart", l_qUart, Q_DIM(l_qUart), l_stkUart, Q_DIM(l_stkUart));
    start_ao(AO_Logger, PRIO_LOGGER, "Logger", l_qLogger, Q_DIM(l_qLogger), l_stkLogger,
             Q_DIM(l_stkLogger));
    start_ao(AO_Capture, PRIO_CAPTURE, "Capture", l_qCapture, Q_DIM(l_qCapture), l_stkCapture,
             Q_DIM(l_stkCapture));
    start_ao(AO_Console, PRIO_CONSOLE, "Console", l_qConsole, Q_DIM(l_qConsole), l_stkConsole,
             Q_DIM(l_stkConsole));

    n = fmt_snprintf(buf, sizeof buf, "QP up tick_hz=%lu core_hz=%lu active=%u" EOL,
                     (unsigned long)configTICK_RATE_HZ, (unsigned long)plat_time_hz(),
                     (unsigned)l_ntasks);
    if (n > 0) {
        (void)plat_uart_write((const uint8_t *)buf, (size_t)n);
    }
    (void)QF_run();
    portDISABLE_INTERRUPTS();
    for (;;) {
    }
}

#ifdef QPF_TRACEPINS
void bsp_trace_prio(unsigned prio)
{
    l_switches++;
    plat_probe_code(prio);
}
#endif
