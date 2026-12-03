#include <string.h>
#include "qpc.h"
#include "fmt.h"
#include "plat_time.h"
#include "plat_uart.h"
#include "pulse.h"
#include "qp_app.h"
#include "signals.h"

Q_DEFINE_THIS_MODULE("pulse")

#define PULSE_PERIOD_TICKS  1000U

typedef struct {
    QEvt     super;
    uint32_t n;
} PulseEvt;

typedef struct {
    QActive  super;
    QTimeEvt timeEvt;
    uint32_t count;
} Pulse;

Q_ASSERT_STATIC(sizeof(PulseEvt) <= QP_EVT_SMALL_BYTES);

static Pulse l_pulse;
QActive * const AO_Pulse = &l_pulse.super;

static QState Pulse_initial(Pulse * const me, QEvt const * const e);
static QState Pulse_counting(Pulse * const me, QEvt const * const e);

void Pulse_ctor(void)
{
    Pulse * const me = &l_pulse;

    QActive_ctor(&me->super, Q_STATE_CAST(&Pulse_initial));
    QTimeEvt_ctorX(&me->timeEvt, &me->super, PULSE_TIMEOUT_SIG, 0U);
}

static QState Pulse_initial(Pulse * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->count = 0U;
    return Q_TRAN(&Pulse_counting);
}

static void say_line(char const *text, uint32_t n)
{
    char buf[48];
    int len = fmt_snprintf(buf, sizeof buf, "%s n=%lu t_ms=%lu\r\n", text, (unsigned long)n,
                           (unsigned long)(plat_time_cycles() / (plat_time_hz() / 1000U)));

    if (len > 0) {
        (void)plat_uart_write((const uint8_t *)buf, (size_t)len);
    }
}

static QState Pulse_counting(Pulse * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->timeEvt, PULSE_PERIOD_TICKS, PULSE_PERIOD_TICKS);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        (void)QTimeEvt_disarm(&me->timeEvt);
        status = Q_HANDLED();
        break;
    case PULSE_TIMEOUT_SIG: {
        PulseEvt * const pe = Q_NEW(PulseEvt, PULSE_REPORT_SIG);

        Q_ASSERT_ID(10, pe != (PulseEvt *)0);
        me->count++;
        pe->n = me->count;
        QACTIVE_POST(&me->super, &pe->super, me);
        status = Q_HANDLED();
        break;
    }
    case PULSE_REPORT_SIG:
        say_line("QP pulse", Q_EVT_CAST(PulseEvt)->n);
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}