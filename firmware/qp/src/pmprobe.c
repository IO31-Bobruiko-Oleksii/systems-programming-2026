#include <stddef.h>
#include <stdint.h>
#include "fmt.h"
#include "plat_button.h"
#include "plat_time.h"
#include "plat_uart.h"

#define EOL         "\r\n"
#define RUN_S       4U
#define SPIN_IN     600U
#define SPIN_OUT    200U

extern volatile uint32_t uwTick;

static volatile uint32_t g_in;
static volatile uint32_t cb_n;
static volatile uint32_t cb_pm1;
static volatile uint32_t cb_in;
static volatile uint32_t m_win;
static volatile uint32_t m_usart;
static volatile uint32_t m_usart_clr;
static volatile uint32_t m_tick;
static volatile uint32_t m_tick_clr;
static volatile uint32_t m_exti;
static volatile uint32_t m_exti_clr;
static volatile uint32_t h_win;
static volatile uint32_t h_usart;
static volatile uint32_t h_usart_clr;
static volatile uint32_t h_on;

static inline uint32_t primask_get(void)
{
    uint32_t r;

    __asm volatile("mrs %0, primask" : "=r"(r) : : "memory");
    return r;
}

static inline void primask_set(uint32_t v)
{
    __asm volatile("msr primask, %0" : : "r"(v) : "memory");
}

static uint32_t usart_isr_n(void)
{
    plat_uart_rx_info_t ri;

    (void)plat_uart_rx_info(&ri);
    return ri.isr_n;
}

static void rx_cb(void)
{
    cb_n++;
    if (primask_get() != 0U) {
        cb_pm1++;
    }
    if (g_in != 0U) {
        cb_in++;
    }
}

static void say(const char *fmt, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    char buf[96];
    int n = fmt_snprintf(buf, sizeof buf, fmt, (unsigned long)a, (unsigned long)b,
                         (unsigned long)c, (unsigned long)d);

    if (n > 0) {
        (void)plat_uart_write((const uint8_t *)buf, (size_t)n);
    }
}

void qp_pmprobe_tick(void)
{
    uint32_t p0;
    uint32_t n0;
    uint32_t n1;
    uint32_t pm;
    uint32_t i;

    if (h_on == 0U) {
        return;
    }
    p0 = primask_get();
    __asm volatile("cpsid i" : : : "memory");
    n0 = usart_isr_n();
    for (i = 0U; i < SPIN_IN; i++) {
        __asm volatile("nop");
    }
    n1 = usart_isr_n();
    pm = primask_get();
    primask_set(p0);
    h_win++;
    if (n1 != n0) {
        h_usart++;
        if (pm == 0U) {
            h_usart_clr++;
        }
    }
}

void qp_pmprobe(void)
{
    uint32_t hz = plat_time_hz();
    uint32_t t_start;
    uint32_t cb0;
    uint32_t ci0;
    uint32_t tk0;
    uint32_t tk1;
    uint32_t ed;
    uint32_t pm;
    uint32_t i;
    uint32_t f;

    plat_uart_set_rx_notify(&rx_cb);
    (void)plat_uart_rx_start();
    (void)plat_button_init();
    say("PMPROBE BEGIN core_hz=%lu" EOL, hz, 0U, 0U, 0U);
    h_on = 1U;
    t_start = plat_time_cycles();
    while ((uint32_t)(plat_time_cycles() - t_start) < RUN_S * hz) {
        cb0 = cb_pm1;
        ci0 = cb_in;
        (void)plat_button_take(&f);
        __asm volatile("cpsid i" : : : "memory");
        g_in = 1U;
        tk0 = uwTick;
        (void)plat_button_take(&f);
        for (i = 0U; i < SPIN_IN; i++) {
            __asm volatile("nop");
        }
        tk1 = uwTick;
        ed = plat_button_take(&f);
        pm = primask_get();
        g_in = 0U;
        __asm volatile("cpsie i" : : : "memory");
        m_win++;
        if (cb_pm1 != cb0 || cb_in != ci0) {
            m_usart++;
            if (pm == 0U) {
                m_usart_clr++;
            }
        }
        if (tk1 != tk0) {
            m_tick++;
            if (pm == 0U) {
                m_tick_clr++;
            }
        }
        if (ed != 0U) {
            m_exti++;
            if (pm == 0U) {
                m_exti_clr++;
            }
        }
        for (i = 0U; i < SPIN_OUT; i++) {
            __asm volatile("nop");
        }
    }
    h_on = 0U;
    say("PMPROBE main windows=%lu usart_cb=%lu usart_cb_in_masked=%lu usart_cb_pm1=%lu" EOL,
        m_win, cb_n, cb_in, cb_pm1);
    say("PMPROBE main usart_hit=%lu usart_pm_cleared=%lu tick_hit=%lu tick_pm_cleared=%lu" EOL,
        m_usart, m_usart_clr, m_tick, m_tick_clr);
    say("PMPROBE main exti_hit=%lu exti_pm_cleared=%lu" EOL, m_exti, m_exti_clr, 0U, 0U);
    say("PMPROBE in_systick windows=%lu usart_hit=%lu usart_pm_cleared=%lu" EOL, h_win,
        h_usart, h_usart_clr, 0U);
    say("PMPROBE DONE" EOL, 0U, 0U, 0U, 0U);
}
