#include "qpc.h"
#include "events.h"
#include "logger.h"
#include "perf.h"
#include "plat_time.h"
#include "qp_app.h"
#include "signals.h"
#ifdef QPF_MUTEX
#include "sdcard.h"
const sdcard_t *Bus_sd(void);
#endif

#define DEFER_LEN       8U
#define POLL_TICKS      100U
#define BACKOFF_TICKS   BSP_MS_TO_TICKS(LOGGER_RETRY_MS)
#define WATCHDOG_TICKS  BSP_MS_TO_TICKS(3000U)

typedef struct {
    QActive   super;
    QEQueue   deferQ;
    QEvtPtr   deferSto[DEFER_LEN];
    QTimeEvt  poll;
    QTimeEvt  tmo;
    QActive  *reply_to;
    logger_t  lg;
    uint32_t  t_req;
    uint32_t  get_n;
    uint8_t   log_on;
} Logger;

static Logger l_logger;
QActive * const AO_Logger = &l_logger.super;

static QState Logger_initial(Logger * const me, QEvt const * const e);
static QState Logger_active(Logger * const me, QEvt const * const e);
static QState Logger_ready(Logger * const me, QEvt const * const e);
static QState Logger_idle(Logger * const me, QEvt const * const e);
static QState Logger_backoff(Logger * const me, QEvt const * const e);
static QState Logger_flushing(Logger * const me, QEvt const * const e);
static QState Logger_reading(Logger * const me, QEvt const * const e);

void Logger_ctor(void)
{
    Logger * const me = &l_logger;

    QActive_ctor(&me->super, Q_STATE_CAST(&Logger_initial));
    QTimeEvt_ctorX(&me->poll, &me->super, LOGGER_POLL_SIG, 0U);
    QTimeEvt_ctorX(&me->tmo, &me->super, LOGGER_RETRY_SIG, 0U);
    QEQueue_init(&me->deferQ, me->deferSto, DEFER_LEN);
    bsp_defer_register("Logger", &me->deferQ);
}

static void add_note(Logger * const me, LogNoteEvt const * const n)
{
    if (me->log_on != 0U) {
        (void)logger_add(&me->lg, n->t_ms, n->raw, n->az, n->tilt, n->flags);
    }
}

static void say_status(Logger const * const me, QActive *to)
{
    perf_stat_t s;

    bsp_meter_get(STAT_LOGFLUSH, &s);
    (void)Uart_sayLast(to,
                   "CMD log OK on=%u seq=%lu stored=%lu blocks=%lu dropped=%lu errors=%lu"
                   " flushes=%lu flush_max_us=%lu",
                   (unsigned)me->log_on, (unsigned long)logger_total(&me->lg),
                   (unsigned long)logger_stored(&me->lg), (unsigned long)me->lg.blocks,
                   (unsigned long)me->lg.dropped, (unsigned long)me->lg.errors,
                   (unsigned long)s.count,
                   (unsigned long)perf_cycles_to_us(s.max, plat_time_hz()));
}

static void say_flush_ok(Logger const * const me, QActive *to, uint32_t us)
{
    (void)Uart_sayLast(to, "CMD log-flush OK stored=%lu blocks=%lu us=%lu",
                   (unsigned long)logger_stored(&me->lg), (unsigned long)me->lg.blocks,
                   (unsigned long)us);
}

static void flush_failed(Logger * const me, plat_status_t st)
{
    logger_failed(&me->lg, bsp_ms());
    if (me->reply_to != (QActive *)0) {
        (void)Uart_failStatus(me->reply_to, "log-flush", (int)st);
        me->reply_to = (QActive *)0;
    }
}

static plat_status_t start_flush(Logger * const me, QActive *reply_to)
{
    BusReqEvt *r;

    me->reply_to = reply_to;
    if (me->lg.blocks >= LOGGER_BLOCKS) {
        return PLAT_ERR_ARG;
    }
#ifdef QPF_MUTEX
    {
        BusDoneEvt *d = Q_NEW_X(BusDoneEvt, 0U, BUS_DONE_SIG);
        plat_status_t st;

        if (d == (BusDoneEvt *)0) {
            return PLAT_ERR_BUS;
        }
        me->t_req = plat_time_cycles();
        bsp_bus_lock();
        QPF_HOG_KICK();
        st = sdcard_write_block(Bus_sd(), LOGGER_FIRST_BLOCK + me->lg.blocks, me->lg.buf);
        bsp_bus_unlock();
        d->us = 0U;
        d->status = (uint8_t)st;
        d->op = (uint8_t)BUS_OP_WRITE_DATA;
        d->type = 0U;
        d->step = (uint8_t)BUS_STEP_NONE;
        d->win_len = 0U;
        QACTIVE_POST(&me->super, &d->super, me);
        return PLAT_OK;
    }
#endif
    r = Q_NEW_X(BusReqEvt, 0U, BUS_REQ_SIG);
    if (r == (BusReqEvt *)0) {
        return PLAT_ERR_BUS;
    }
    r->replyTo = &me->super;
    r->data = me->lg.buf;
    r->block = LOGGER_FIRST_BLOCK + me->lg.blocks;
    r->win_off = 0U;
    r->win_len = 0U;
    r->op = BUS_OP_WRITE_DATA;
    me->t_req = plat_time_cycles();
    QACTIVE_POST(AO_Bus, &r->super, me);
    return PLAT_OK;
}

static QState try_flush(Logger * const me)
{
    QState status = Q_HANDLED();

    if (me->log_on != 0U && logger_due(&me->lg, bsp_ms()) != 0) {
        plat_status_t st = start_flush(me, (QActive *)0);

        if (st == PLAT_OK) {
            status = Q_TRAN(&Logger_flushing);
        } else {
            flush_failed(me, st);
        }
    }
    return status;
}

static plat_status_t start_read(Logger * const me, QActive *reply_to, uint32_t n)
{
    BusReqEvt *r = Q_NEW_X(BusReqEvt, 0U, BUS_REQ_SIG);

    if (r == (BusReqEvt *)0) {
        return PLAT_ERR_BUS;
    }
    r->replyTo = &me->super;
    r->data = (const uint8_t *)0;
    r->block = LOGGER_FIRST_BLOCK + n / LOGGER_RECORDS_PER_BLOCK;
    r->win_off = (uint16_t)((n % LOGGER_RECORDS_PER_BLOCK) * LOGGER_RECORD_SIZE);
    r->win_len = (uint8_t)LOGGER_RECORD_SIZE;
    r->op = BUS_OP_READ;
    me->reply_to = reply_to;
    me->get_n = n;
    QACTIVE_POST(AO_Bus, &r->super, me);
    return PLAT_OK;
}

static void say_get_failed(Logger const * const me, uint8_t step, int status)
{
    (void)Uart_failStep(me->reply_to, "log-get", (step == (uint8_t)BUS_STEP_INIT) ? "init" : "read",
                    status);
}

static void say_get_ok(Logger const * const me, BusDoneEvt const * const bd)
{
    logger_record_t r;
    int valid = logger_decode(bd->win, &r);

    (void)Uart_sayLast(me->reply_to,
                   "CMD log-get OK n=%lu t_ms=%lu raw=%u,%u,%u,%u az=%u tilt=%u flags=%u ok=%d",
                   (unsigned long)me->get_n, (unsigned long)r.t_ms, (unsigned)r.raw[0],
                   (unsigned)r.raw[1], (unsigned)r.raw[2], (unsigned)r.raw[3], (unsigned)r.az,
                   (unsigned)r.tilt, (unsigned)r.flags, valid);
}

static QState Logger_initial(Logger * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    logger_init(&me->lg);
    me->log_on = 0U;
    me->reply_to = (QActive *)0;
    QActive_subscribe(&me->super, BUS_FAULT_SIG);
    QActive_subscribe(&me->super, BUS_OK_SIG);
    QTimeEvt_armX(&me->poll, POLL_TICKS, POLL_TICKS);
    return Q_TRAN(&Logger_idle);
}

static QState Logger_active(Logger * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case LOG_REQ_SIG: {
        LogReqEvt const * const rq = Q_EVT_CAST(LogReqEvt);

        if (rq->id == (uint8_t)LOG_ON) {
            me->log_on = 1U;
            (void)Uart_sayLast(rq->done_to, "CMD log OK on=1");
            status = Q_HANDLED();
        } else if (rq->id == (uint8_t)LOG_OFF) {
            me->log_on = 0U;
            (void)Uart_sayLast(rq->done_to, "CMD log OK on=0");
            status = Q_HANDLED();
        } else if (rq->id == (uint8_t)LOG_STATUS) {
            say_status(me, rq->done_to);
            status = Q_HANDLED();
        } else {
            status = Q_SUPER(&QHsm_top);
        }
        break;
    }
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}

static QState Logger_ready(Logger * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        (void)QActive_recall(&me->super, &me->deferQ);
        status = Q_HANDLED();
        break;
    case LOG_NOTE_SIG:
        add_note(me, Q_EVT_CAST(LogNoteEvt));
        (void)QActive_recall(&me->super, &me->deferQ);
        status = Q_HANDLED();
        break;
    case LOG_REQ_SIG: {
        LogReqEvt const * const rq = Q_EVT_CAST(LogReqEvt);

        if (rq->id == (uint8_t)LOG_FLUSH) {
            if (logger_total(&me->lg) == logger_stored(&me->lg)) {
                say_flush_ok(me, rq->done_to, 0U);
                (void)QActive_recall(&me->super, &me->deferQ);
                status = Q_HANDLED();
            } else {
                plat_status_t st = start_flush(me, rq->done_to);

                if (st == PLAT_OK) {
                    status = Q_TRAN(&Logger_flushing);
                } else {
                    flush_failed(me, st);
                    status = Q_HANDLED();
                }
            }
        } else if (rq->id == (uint8_t)LOG_GET) {
            if (rq->n >= logger_stored(&me->lg)) {
                (void)Uart_sayFail(rq->done_to, "CMD log-get FAIL reason=range stored=%lu",
                               (unsigned long)logger_stored(&me->lg));
                (void)QActive_recall(&me->super, &me->deferQ);
                status = Q_HANDLED();
            } else if (start_read(me, rq->done_to, rq->n) == PLAT_OK) {
                status = Q_TRAN(&Logger_reading);
            } else {
                (void)Uart_failStep(rq->done_to, "log-get", "read", (int)PLAT_ERR_BUS);
                status = Q_HANDLED();
            }
        } else {
            status = Q_SUPER(&Logger_active);
        }
        break;
    }
    default:
        status = Q_SUPER(&Logger_active);
        break;
    }
    return status;
}

static QState Logger_idle(Logger * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case LOGGER_POLL_SIG:
        status = try_flush(me);
        break;
    case LOG_NOTE_SIG:
        add_note(me, Q_EVT_CAST(LogNoteEvt));
        status = (me->lg.count >= LOGGER_RECORDS_PER_BLOCK) ? try_flush(me) : Q_HANDLED();
        if (status == Q_RET_HANDLED) {
            (void)QActive_recall(&me->super, &me->deferQ);
        }
        break;
    case BUS_FAULT_SIG:
        status = Q_TRAN(&Logger_backoff);
        break;
    default:
        status = Q_SUPER(&Logger_ready);
        break;
    }
    return status;
}

static QState Logger_backoff(Logger * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->tmo, BACKOFF_TICKS, 0U);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        (void)QTimeEvt_disarm(&me->tmo);
        status = Q_HANDLED();
        break;
    case LOGGER_RETRY_SIG:
    case BUS_OK_SIG:
        status = Q_TRAN(&Logger_idle);
        break;
    case LOGGER_POLL_SIG:
    case BUS_FAULT_SIG:
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Logger_ready);
        break;
    }
    return status;
}

static QState Logger_flushing(Logger * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->tmo, WATCHDOG_TICKS, 0U);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        (void)QTimeEvt_disarm(&me->tmo);
        status = Q_HANDLED();
        break;
    case LOG_NOTE_SIG:
        if (!QActive_defer(&me->super, &me->deferQ, e)) {
            bsp_count_add(CNT_LOG_DROPPED, 1U);
        }
        status = Q_HANDLED();
        break;
    case LOG_REQ_SIG: {
        LogReqEvt const * const rq = Q_EVT_CAST(LogReqEvt);

        if (rq->id == (uint8_t)LOG_FLUSH || rq->id == (uint8_t)LOG_GET) {
            if (!QActive_defer(&me->super, &me->deferQ, e)) {
                (void)Uart_failReason(rq->done_to, "log", "busy");
            }
            status = Q_HANDLED();
        } else {
            status = Q_SUPER(&Logger_active);
        }
        break;
    }
    case BUS_DONE_SIG: {
        BusDoneEvt const * const bd = Q_EVT_CAST(BusDoneEvt);

        if (bd->op != (uint8_t)BUS_OP_WRITE_DATA) {
            status = Q_HANDLED();
        } else if (bd->status == (uint8_t)PLAT_OK) {
            logger_flushed(&me->lg);
            bsp_meter_add(STAT_LOGFLUSH, plat_time_cycles() - me->t_req);
            if (me->reply_to != (QActive *)0) {
                say_flush_ok(me, me->reply_to, bd->us);
                me->reply_to = (QActive *)0;
            }
            status = Q_TRAN(&Logger_idle);
        } else {
            flush_failed(me, (plat_status_t)bd->status);
            status = Q_TRAN(&Logger_backoff);
        }
        break;
    }
    case LOGGER_RETRY_SIG:
        flush_failed(me, PLAT_ERR_TIMEOUT);
        status = Q_TRAN(&Logger_backoff);
        break;
    case BUS_FAULT_SIG:
    case BUS_OK_SIG:
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Logger_active);
        break;
    }
    return status;
}

static QState Logger_reading(Logger * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->tmo, WATCHDOG_TICKS, 0U);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        (void)QTimeEvt_disarm(&me->tmo);
        status = Q_HANDLED();
        break;
    case LOG_NOTE_SIG:
        add_note(me, Q_EVT_CAST(LogNoteEvt));
        status = Q_HANDLED();
        break;
    case LOG_REQ_SIG: {
        LogReqEvt const * const rq = Q_EVT_CAST(LogReqEvt);

        if (rq->id == (uint8_t)LOG_FLUSH || rq->id == (uint8_t)LOG_GET) {
            if (!QActive_defer(&me->super, &me->deferQ, e)) {
                (void)Uart_failReason(rq->done_to, "log", "busy");
            }
            status = Q_HANDLED();
        } else {
            status = Q_SUPER(&Logger_active);
        }
        break;
    }
    case BUS_DONE_SIG: {
        BusDoneEvt const * const bd = Q_EVT_CAST(BusDoneEvt);

        if (bd->op != (uint8_t)BUS_OP_READ) {
            status = Q_HANDLED();
        } else {
            if (bd->status != (uint8_t)PLAT_OK) {
                say_get_failed(me, bd->step, (int)bd->status);
            } else if (bd->win_len != (uint8_t)LOGGER_RECORD_SIZE) {
                say_get_failed(me, (uint8_t)BUS_STEP_READ, (int)PLAT_ERR_ARG);
            } else {
                say_get_ok(me, bd);
            }
            me->reply_to = (QActive *)0;
            status = Q_TRAN(&Logger_idle);
        }
        break;
    }
    case LOGGER_RETRY_SIG:
        say_get_failed(me, (uint8_t)BUS_STEP_READ, (int)PLAT_ERR_TIMEOUT);
        me->reply_to = (QActive *)0;
        status = Q_TRAN(&Logger_idle);
        break;
    case BUS_FAULT_SIG:
    case BUS_OK_SIG:
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Logger_active);
        break;
    }
    return status;
}
