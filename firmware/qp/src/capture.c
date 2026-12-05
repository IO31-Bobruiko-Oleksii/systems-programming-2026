#include "qpc.h"
#include "events.h"
#include "plat_time.h"
#include "qp_app.h"
#include "signals.h"

#define TIME_PROBE_PAIRS   20000U
#define PAIRS_PER_SLICE    100U
#define LOAD_PASS_TICKS    BSP_MS_TO_TICKS(5U)

typedef struct {
    QActive  super;
    QTimeEvt pass;
    QActive *reply_to;
    uint32_t us;
    uint32_t quota;
    uint32_t end;
    uint32_t smallest;
    uint32_t backsteps;
    uint32_t pairs;
    uint8_t  active;
    uint8_t  pending;
} Capture;

static Capture l_capture;
QActive * const AO_Capture = &l_capture.super;

static const QEvt l_slice = QEVT_INITIALIZER(LOAD_SLICE_SIG);
static const QEvt l_resync = QEVT_INITIALIZER(SENSOR_RESYNC_SIG);

static QState Capture_initial(Capture * const me, QEvt const * const e);
static QState Capture_active(Capture * const me, QEvt const * const e);
static QState Capture_idle(Capture * const me, QEvt const * const e);
static QState Capture_loading(Capture * const me, QEvt const * const e);
static QState Capture_burning(Capture * const me, QEvt const * const e);
static QState Capture_resting(Capture * const me, QEvt const * const e);
static QState Capture_timing(Capture * const me, QEvt const * const e);

void Capture_ctor(void)
{
    Capture * const me = &l_capture;

    QActive_ctor(&me->super, Q_STATE_CAST(&Capture_initial));
    QTimeEvt_ctorX(&me->pass, &me->super, LOAD_PASS_SIG, 0U);
}

static void post_slice(Capture * const me)
{
    if (me->pending == 0U) {
        me->pending = 1U;
        QACTIVE_POST(&me->super, &l_slice, me);
    }
}

static void say_busy(LoadReqEvt const * const rq)
{
    (void)Uart_failReason(rq->done_to, (rq->id == (uint8_t)LOAD_TIME) ? "time" : "load", "busy");
}

static void start_run(Capture * const me, LoadReqEvt const * const rq)
{
    uint32_t per_ms = plat_time_hz() / 1000U;

    bsp_meter_reset();
    QACTIVE_POST(AO_Sensor, &l_resync, me);
    me->us = rq->us;
    me->end = plat_time_cycles() + rq->ms * per_ms;
    (void)Uart_sayLast(rq->done_to, "CMD load OK us=%lu ms=%lu", (unsigned long)rq->us,
                   (unsigned long)rq->ms);
}

static void run_over(Capture * const me)
{
    LoadDoneEvt *d = Q_NEW_X(LoadDoneEvt, 0U, LOAD_DONE_SIG);

    if (d == (LoadDoneEvt *)0) {
        bsp_count_add(CNT_PRINT_DROPPED, 1U);
        return;
    }
    d->us = me->us;
    d->ms = bsp_window_ms();
    QACTIVE_POST(AO_Console, &d->super, me);
}

static QState Capture_initial(Capture * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->us = 0U;
    me->active = 0U;
    me->pending = 0U;
    return Q_TRAN(&Capture_idle);
}

static QState Capture_active(Capture * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case LOAD_REQ_SIG: {
        LoadReqEvt const * const rq = Q_EVT_CAST(LoadReqEvt);

        if (rq->id == (uint8_t)LOAD_STATUS) {
            (void)Uart_sayLast(rq->done_to, "CMD load OK us=%lu active=%u",
                           (unsigned long)me->us, (unsigned)me->active);
        } else {
            say_busy(rq);
        }
        status = Q_HANDLED();
        break;
    }
    case LOAD_SLICE_SIG:
        me->pending = 0U;
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}

static QState Capture_idle(Capture * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case LOAD_REQ_SIG: {
        LoadReqEvt const * const rq = Q_EVT_CAST(LoadReqEvt);

        if (rq->id == (uint8_t)LOAD_RUN) {
            start_run(me, rq);
            status = Q_TRAN(&Capture_loading);
        } else if (rq->id == (uint8_t)LOAD_TIME) {
            me->reply_to = rq->done_to;
            status = Q_TRAN(&Capture_timing);
        } else {
            status = Q_SUPER(&Capture_active);
        }
        break;
    }
    default:
        status = Q_SUPER(&Capture_active);
        break;
    }
    return status;
}

static QState Capture_loading(Capture * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        me->active = 1U;
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        me->active = 0U;
        (void)QTimeEvt_disarm(&me->pass);
        status = Q_HANDLED();
        break;
    case Q_INIT_SIG:
        status = Q_TRAN(&Capture_burning);
        break;
    case LOAD_REQ_SIG: {
        LoadReqEvt const * const rq = Q_EVT_CAST(LoadReqEvt);

        if (rq->id == (uint8_t)LOAD_RUN) {
            start_run(me, rq);
            status = Q_TRAN(&Capture_loading);
        } else {
            status = Q_SUPER(&Capture_active);
        }
        break;
    }
    default:
        status = Q_SUPER(&Capture_active);
        break;
    }
    return status;
}

static QState Capture_burning(Capture * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        me->quota = me->us * (plat_time_hz() / 1000000U);
        post_slice(me);
        status = Q_HANDLED();
        break;
    case LOAD_SLICE_SIG: {
#ifdef QPF_ONESTEP
        uint32_t slice = me->quota;
#else
        uint32_t slice = plat_time_hz() / 2000U;
#endif

        me->pending = 0U;
        if (me->quota != 0U) {
            uint32_t n = (me->quota < slice) ? me->quota : slice;
            uint32_t t0 = plat_time_cycles();
            uint32_t now = t0;

            while ((uint32_t)(now - t0) < n) {
                now = plat_time_cycles();
            }
            me->quota -= n;
        }
        if (me->quota != 0U) {
            post_slice(me);
            status = Q_HANDLED();
        } else if ((int32_t)(plat_time_cycles() - me->end) >= 0) {
            run_over(me);
            status = Q_TRAN(&Capture_idle);
        } else {
            status = Q_TRAN(&Capture_resting);
        }
        break;
    }
    default:
        status = Q_SUPER(&Capture_loading);
        break;
    }
    return status;
}

static QState Capture_resting(Capture * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->pass, LOAD_PASS_TICKS, 0U);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        (void)QTimeEvt_disarm(&me->pass);
        status = Q_HANDLED();
        break;
    case LOAD_PASS_SIG:
        status = Q_TRAN(&Capture_burning);
        break;
    default:
        status = Q_SUPER(&Capture_loading);
        break;
    }
    return status;
}

static QState Capture_timing(Capture * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        me->pairs = 0U;
        me->smallest = UINT32_MAX;
        me->backsteps = 0U;
        post_slice(me);
        status = Q_HANDLED();
        break;
    case LOAD_SLICE_SIG: {
        unsigned i;

        me->pending = 0U;
        for (i = 0U; i < PAIRS_PER_SLICE; i++) {
            uint32_t a = plat_time_cycles();
            uint32_t b = plat_time_cycles();
            uint32_t d = b - a;

            if ((int32_t)d < 0) {
                me->backsteps++;
            } else if (d < me->smallest) {
                me->smallest = d;
            }
        }
        me->pairs += PAIRS_PER_SLICE;
        if (me->pairs < TIME_PROBE_PAIRS) {
            post_slice(me);
            status = Q_HANDLED();
        } else {
            (void)Uart_sayLast(me->reply_to,
                           "CMD time OK hz=%lu read_cycles=%lu backsteps=%lu",
                           (unsigned long)plat_time_hz(), (unsigned long)me->smallest,
                           (unsigned long)me->backsteps);
            status = Q_TRAN(&Capture_idle);
        }
        break;
    }
    default:
        status = Q_SUPER(&Capture_active);
        break;
    }
    return status;
}
