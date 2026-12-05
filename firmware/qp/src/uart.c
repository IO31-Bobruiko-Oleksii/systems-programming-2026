#include <stdarg.h>
#include <string.h>
#include "qpc.h"
#include "events.h"
#include "fmt.h"
#include "plat_uart.h"
#include "qp_app.h"
#include "signals.h"

#define TX_SLICE_BYTES  8U
#define DEFER_LEN       4U

typedef struct {
    QActive  super;
    QEQueue  deferQ;
    QEvtPtr  deferSto[DEFER_LEN];
    QActive *done_to;
    uint32_t tx_errors;
    uint8_t  len;
    uint8_t  sent;
    uint8_t  last;
    uint8_t  ok;
    char     txbuf[PRINT_TEXT_MAX];
} Uart;

static Uart l_uart;
QActive * const AO_Uart = &l_uart.super;

static const QEvt l_txStep = QEVT_INITIALIZER(TX_STEP_SIG);

static QState Uart_initial(Uart * const me, QEvt const * const e);
static QState Uart_active(Uart * const me, QEvt const * const e);
static QState Uart_idle(Uart * const me, QEvt const * const e);
static QState Uart_sending(Uart * const me, QEvt const * const e);

void Uart_ctor(void)
{
    Uart * const me = &l_uart;

    QActive_ctor(&me->super, Q_STATE_CAST(&Uart_initial));
    QEQueue_init(&me->deferQ, me->deferSto, DEFER_LEN);
    bsp_defer_register("Uart", &me->deferQ);
}

static bool say_v(QActive *done_to, uint8_t last, uint8_t ok, const char *fmt, va_list ap)
{
    PrintEvt *pe = Q_NEW_X(PrintEvt, 0U, PRINT_SIG);
    int n;

    if (pe == (PrintEvt *)0) {
        bsp_count_add(CNT_PRINT_DROPPED, 1U);
        return false;
    }
    n = fmt_vsnprintf(pe->text, sizeof pe->text - 2U, fmt, ap);
    if (n < 0) {
        n = 0;
    }
    if ((size_t)n >= sizeof pe->text - 2U) {
        n = (int)sizeof pe->text - 3;
    }
    pe->text[n] = '\r';
    pe->text[n + 1] = '\n';
    pe->text[n + 2] = '\0';
    pe->done_to = done_to;
    pe->last = last;
    pe->ok = ok;
    QACTIVE_POST(AO_Uart, &pe->super, (void *)0);
    return true;
}

#define SAY_FORM(name_, last_, ok_)                                  \
    bool name_(QActive *done_to, const char *fmt, ...)               \
    {                                                                \
        va_list ap;                                                  \
        bool r;                                                      \
        va_start(ap, fmt);                                           \
        r = say_v(done_to, (last_), (ok_), fmt, ap);                 \
        va_end(ap);                                                  \
        return r;                                                    \
    }

SAY_FORM(Uart_say, 0U, 1U)
SAY_FORM(Uart_sayBad, 0U, 0U)
SAY_FORM(Uart_sayLast, 1U, 1U)
SAY_FORM(Uart_sayFail, 1U, 0U)

bool Uart_sayEx(QActive *done_to, uint8_t last, uint8_t ok, const char *fmt, ...)
{
    va_list ap;
    bool r;

    va_start(ap, fmt);
    r = say_v(done_to, last, ok, fmt, ap);
    va_end(ap);
    return r;
}

bool Uart_failReason(QActive *done_to, const char *cmd, const char *why)
{
    return Uart_sayFail(done_to, "CMD %s FAIL reason=%s", cmd, why);
}

bool Uart_failStatus(QActive *done_to, const char *cmd, int status)
{
    return Uart_sayFail(done_to, "CMD %s FAIL status=%d", cmd, status);
}

bool Uart_failStep(QActive *done_to, const char *cmd, const char *step, int status)
{
    return Uart_sayFail(done_to, "CMD %s FAIL step=%s status=%d", cmd, step, status);
}

static QState Uart_initial(Uart * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->len = 0U;
    me->sent = 0U;
    me->tx_errors = 0U;
    return Q_TRAN(&Uart_idle);
}

static QState Uart_active(Uart * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    return Q_SUPER(&QHsm_top);
}

static QState Uart_idle(Uart * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        (void)QActive_recall(&me->super, &me->deferQ);
        status = Q_HANDLED();
        break;
    case PRINT_SIG: {
        PrintEvt const * const pe = Q_EVT_CAST(PrintEvt);
        size_t n = strlen(pe->text);

        if (n >= sizeof me->txbuf) {
            n = sizeof me->txbuf - 1U;
        }
        memcpy(me->txbuf, pe->text, n);
        me->len = (uint8_t)n;
        me->sent = 0U;
        me->done_to = pe->done_to;
        me->last = pe->last;
        me->ok = pe->ok;
        QACTIVE_POST(&me->super, &l_txStep, me);
        status = Q_TRAN(&Uart_sending);
        break;
    }
    case TX_STEP_SIG:
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Uart_active);
        break;
    }
    return status;
}

static QState Uart_sending(Uart * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case TX_STEP_SIG: {
        size_t n = (size_t)(me->len - me->sent);
        plat_status_t st;

        if (n > TX_SLICE_BYTES) {
            n = TX_SLICE_BYTES;
        }
        st = plat_uart_write((const uint8_t *)&me->txbuf[me->sent], n);
        if (st != PLAT_OK) {
            me->tx_errors++;
            me->ok = 0U;
            me->sent = me->len;
        } else {
            me->sent = (uint8_t)(me->sent + n);
        }
        if (me->sent < me->len) {
            QACTIVE_POST(&me->super, &l_txStep, me);
            status = Q_HANDLED();
        } else {
            if (me->done_to != (QActive *)0) {
                PrintDoneEvt *pd = Q_NEW_X(PrintDoneEvt, 0U, PRINT_DONE_SIG);

                if (pd != (PrintDoneEvt *)0) {
                    pd->last = me->last;
                    pd->ok = me->ok;
                    QACTIVE_POST(me->done_to, &pd->super, me);
                }
            }
            status = Q_TRAN(&Uart_idle);
        }
        break;
    }
    case PRINT_SIG:
        if (!QActive_defer(&me->super, &me->deferQ, e)) {
            bsp_count_add(CNT_PRINT_DROPPED, 1U);
        }
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Uart_active);
        break;
    }
    return status;
}
