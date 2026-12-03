#include <stdint.h>
#include <string.h>
#include "qpc.h"
#include "fmt.h"
#include "plat_probe.h"
#include "plat_time.h"
#include "plat_uart.h"
#include "pulse.h"
#include "qp_app.h"
#include "signals.h"

void xPortSysTickHandler(void);

#define EOL                 "\r\n"
#define IDLE_STACK_WORDS    configMINIMAL_STACK_SIZE
#define PULSE_QUEUE_LEN     4U
#define PULSE_STACK_WORDS   128U
#define SMALL_POOL_BLOCKS   8U
#define SUBSCRIBER_SIGNALS  MAX_SIG

typedef struct {
    QEvt     super;
    uint32_t w[(QP_EVT_SMALL_BYTES - sizeof(QEvt)) / sizeof(uint32_t)];
} SmallEvt;

static QEvtPtr         l_pulseQueue[PULSE_QUEUE_LEN];
static StackType_t     l_pulseStack[PULSE_STACK_WORDS];
static QF_MPOOL_EL(SmallEvt) l_smallPool[SMALL_POOL_BLOCKS];
static QSubscrList     l_subscrSto[SUBSCRIBER_SIGNALS];
static StaticTask_t    l_idleTcb;
static StackType_t     l_idleStack[IDLE_STACK_WORDS];
static volatile uint32_t l_switches;

static const volatile uintptr_t l_keep[] = {
    (uintptr_t)app_run_command, (uintptr_t)app_console_read, (uintptr_t)app_service_button,
    (uintptr_t)app_service_track, (uintptr_t)app_service_log, (uintptr_t)app_service_load
};

static void panic_text(const char *text)
{
    portDISABLE_INTERRUPTS();
    plat_uart_panic_write((const uint8_t *)text, strlen(text));
    for (;;) {
    }
}

void bsp_assert(unsigned line)
{
    char buf[40];
    int n = fmt_snprintf(buf, sizeof buf, "FATAL assert line=%u" EOL, line);

    portDISABLE_INTERRUPTS();
    if (n > 0) {
        plat_uart_panic_write((const uint8_t *)buf, (size_t)n);
    }
    for (;;) {
    }
}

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

    QTIMEEVT_TICK_FROM_ISR(0U, &woken, (void *)0);
    portYIELD_FROM_ISR(woken);
}

void bsp_trace_switched_in(void)
{
    l_switches++;
    if (xTaskGetCurrentTaskHandle() == xTaskGetIdleTaskHandle()) {
        plat_probe_clear(PLAT_PROBE_BUSY);
    } else {
        plat_probe_set(PLAT_PROBE_BUSY);
    }
}

void qp_systick(void)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
}

void QF_onStartup(void)
{
}

void QF_onCleanup(void)
{
}

#ifdef QP_SDPROBE
void qp_sdprobe(void);
#endif

void qp_start(app_t *app)
{
    char buf[64];
    int n;

    (void)app;
    (void)l_keep[0];
#ifdef QP_SDPROBE
    qp_sdprobe();
#endif
    QF_init();
    QF_poolInit(l_smallPool, sizeof l_smallPool, sizeof l_smallPool[0]);
    QActive_psInit(l_subscrSto, Q_DIM(l_subscrSto));

    Pulse_ctor();
    QActive_setAttr(AO_Pulse, TASK_NAME_ATTR, "Pulse");
    QActive_start(AO_Pulse, 1U, l_pulseQueue, Q_DIM(l_pulseQueue), l_pulseStack,
                  sizeof l_pulseStack, (void *)0);

    n = fmt_snprintf(buf, sizeof buf, "QP up tick_hz=%lu core_hz=%lu active=%u" EOL,
                     (unsigned long)configTICK_RATE_HZ, (unsigned long)plat_time_hz(),
                     (unsigned)QF_MAX_ACTIVE);
    if (n > 0) {
        (void)plat_uart_write((const uint8_t *)buf, (size_t)n);
    }
    (void)QF_run();
    panic_text("FATAL scheduler returned" EOL);
}
