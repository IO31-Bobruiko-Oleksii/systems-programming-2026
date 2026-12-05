#include <string.h>
#include "qpc.h"
#include "events.h"
#include "perf.h"
#include "plat_spi.h"
#include "plat_time.h"
#include "qp_app.h"
#include "sdcard.h"
#include "signals.h"
#if defined(QPF_BUS_DELAY_MS) || defined(QPF_BUS_POLL_BLOCK)
#include "task.h"
#endif

Q_DEFINE_THIS_MODULE("bus")

#define DEFER_LEN         4U
#define WRITE_POLL_SLICE  16U
#define FAULT_AFTER       3U
#define RETRY_TICKS       1000U

typedef struct {
    QActive        super;
    QEQueue        deferQ;
    QEvtPtr        deferSto[DEFER_LEN];
    QTimeEvt       retry;
    sdcard_t       sd;
    sdcard_write_t w;
    BusReqEvt      cur;
    uint32_t       t0;
#ifdef QPF_FAULTS
    uint32_t       spin_end;
#endif
    uint16_t       inject;
    plat_status_t  spi_init;
    uint8_t        fails;
    uint8_t        block[SDCARD_BLOCK_SIZE];
} Bus;

static Bus l_bus;
QActive * const AO_Bus = &l_bus.super;

static const QEvt l_busFault = QEVT_INITIALIZER(BUS_FAULT_SIG);
static const QEvt l_busOk = QEVT_INITIALIZER(BUS_OK_SIG);
static const QEvt l_busPoll = QEVT_INITIALIZER(BUS_POLL_SIG);
#ifdef QPF_FAULTS
static const QEvt l_spin = QEVT_INITIALIZER(FAULT_SPIN2_SIG);
#endif

static QState Bus_initial(Bus * const me, QEvt const * const e);
static QState Bus_active(Bus * const me, QEvt const * const e);
static QState Bus_uninit(Bus * const me, QEvt const * const e);
static QState Bus_ready(Bus * const me, QEvt const * const e);
static QState Bus_writing(Bus * const me, QEvt const * const e);
static QState Bus_fault(Bus * const me, QEvt const * const e);

void Bus_ctor(void)
{
    Bus * const me = &l_bus;

    QActive_ctor(&me->super, Q_STATE_CAST(&Bus_initial));
    QTimeEvt_ctorX(&me->retry, &me->super, BUS_RETRY_SIG, 0U);
    QEQueue_init(&me->deferQ, me->deferSto, DEFER_LEN);
    bsp_defer_register("Bus", &me->deferQ);
}

static uint8_t step_of(uint8_t op)
{
    switch (op) {
    case BUS_OP_INIT:  return BUS_STEP_INIT;
    case BUS_OP_READ:  return BUS_STEP_READ;
    default:           return BUS_STEP_WRITE;
    }
}

static QStateHandler idle_state(Bus const * const me)
{
    return Q_STATE_CAST((me->sd.type != SD_TYPE_NONE) ? &Bus_ready : &Bus_uninit);
}

static void begin(Bus * const me, BusReqEvt const * const req)
{
#ifdef QPF_MUTEX
    bsp_bus_lock();
#endif
#ifdef QPF_BUS_DELAY_MS
    vTaskDelay(pdMS_TO_TICKS(QPF_BUS_DELAY_MS));
#endif
    me->cur = *req;
    me->t0 = plat_time_cycles();
    if (req->op == (uint8_t)BUS_OP_WRITE_DATA) {
        QPF_HOG_KICK();
    }
}

static void reply(Bus * const me, plat_status_t st, uint8_t step)
{
    BusReqEvt const * const req = &me->cur;
    BusDoneEvt *bd;

#ifdef QPF_MUTEX
    bsp_bus_unlock();
#endif
    bd = Q_NEW_X(BusDoneEvt, 0U, BUS_DONE_SIG);
    if (bd == (BusDoneEvt *)0) {
        bsp_count_add(CNT_PRINT_DROPPED, 1U);
        return;
    }
    bd->us = perf_cycles_to_us(plat_time_cycles() - me->t0, plat_time_hz());
    bd->status = (uint8_t)st;
    bd->op = req->op;
    bd->type = (uint8_t)me->sd.type;
    bd->step = (st == PLAT_OK) ? (uint8_t)BUS_STEP_NONE : step;
    bd->sig[0] = 0U;
    bd->sig[1] = 0U;
    bd->win_len = 0U;
    if (st == PLAT_OK && req->op == BUS_OP_READ) {
        bd->sig[0] = me->block[SDCARD_BLOCK_SIZE - 2U];
        bd->sig[1] = me->block[SDCARD_BLOCK_SIZE - 1U];
        if (req->win_len != 0U && req->win_len <= BUS_WIN_MAX &&
            (uint32_t)req->win_off + req->win_len <= SDCARD_BLOCK_SIZE) {
            memcpy(bd->win, &me->block[req->win_off], req->win_len);
            bd->win_len = req->win_len;
        }
    }
    QACTIVE_POST(req->replyTo, &bd->super, me);
}

static QStateHandler finish(Bus * const me, plat_status_t st, uint8_t step)
{
    QStateHandler next = idle_state(me);

    reply(me, st, step);
    if (st == PLAT_OK) {
        me->fails = 0U;
    } else {
        me->fails++;
        if (me->fails >= FAULT_AFTER) {
            QACTIVE_PUBLISH(&l_busFault, &me->super);
            next = Q_STATE_CAST(&Bus_fault);
        }
    }
    (void)QActive_recall(&me->super, &me->deferQ);
    return next;
}

static plat_status_t do_init(Bus * const me)
{
    if (me->inject != 0U) {
        me->inject--;
        me->sd.type = SD_TYPE_NONE;
        return PLAT_ERR_BUS;
    }
    if (me->spi_init != PLAT_OK) {
        return me->spi_init;
    }
    return sdcard_init(&me->sd);
}

static plat_status_t ensure_init(Bus * const me)
{
    if (me->sd.type != SD_TYPE_NONE) {
        return PLAT_OK;
    }
    return do_init(me);
}

static QStateHandler run_request(Bus * const me, BusReqEvt const * const req)
{
    plat_status_t st;
    uint32_t i;

    begin(me, req);
    switch (req->op) {
    case BUS_OP_INIT:
        return finish(me, do_init(me), BUS_STEP_INIT);

    case BUS_OP_READ:
        st = ensure_init(me);
        if (st != PLAT_OK) {
            return finish(me, st, BUS_STEP_INIT);
        }
        if (me->inject != 0U) {
            me->inject--;
            return finish(me, PLAT_ERR_BUS, BUS_STEP_READ);
        }
        return finish(me, sdcard_read_block(&me->sd, req->block, me->block), BUS_STEP_READ);

    case BUS_OP_WRITE_FILL:
    case BUS_OP_WRITE_DATA: {
        const uint8_t *src = me->block;

        st = ensure_init(me);
        if (st != PLAT_OK) {
            return finish(me, st, BUS_STEP_INIT);
        }
        if (me->inject != 0U) {
            me->inject--;
            return finish(me, PLAT_ERR_BUS, BUS_STEP_WRITE);
        }
        if (req->op == BUS_OP_WRITE_FILL) {
            for (i = 0U; i < SDCARD_BLOCK_SIZE; i++) {
                me->block[i] = (uint8_t)(i + req->block);
            }
        } else {
            src = req->data;
        }
        st = sdcard_write_start(&me->sd, req->block, src, &me->w);
        if (st != PLAT_OK) {
            return finish(me, st, BUS_STEP_WRITE);
        }
#ifdef QPF_BUS_POLL_BLOCK
        do {
            vTaskDelay(1U);
            st = sdcard_write_poll(&me->sd, &me->w, 1U);
        } while (st == PLAT_OK && me->w.done == 0U);
        return finish(me, st, BUS_STEP_WRITE);
#else
        QACTIVE_POST(&me->super, &l_busPoll, me);
        return Q_STATE_CAST(&Bus_writing);
#endif
    }
#ifdef QPF_BUSCLI
    case BUS_OP_PROBE: {
        uint8_t tx = 0xFFU;
        uint8_t rx = 0U;

        (void)plat_spi_transfer(&tx, &rx, 1U);
        return finish(me, PLAT_OK, BUS_STEP_NONE);
    }
#endif
    default:
        Q_ERROR();
        return idle_state(me);
    }
}

#ifdef QPF_MUTEX
const sdcard_t *Bus_sd(void)
{
    return &l_bus.sd;
}
#endif

static QState Bus_initial(Bus * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->spi_init = plat_spi_init();
    me->sd.type = SD_TYPE_NONE;
    me->fails = 0U;
    me->inject = 0U;
    return Q_TRAN(&Bus_uninit);
}

static QState Bus_active(Bus * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case BUS_REQ_SIG: {
        BusReqEvt const * const req = Q_EVT_CAST(BusReqEvt);

        if (req->op == BUS_OP_SPI_STATUS) {
            begin(me, req);
            reply(me, me->spi_init, BUS_STEP_INIT);
            status = Q_HANDLED();
        } else {
            status = Q_TRAN(run_request(me, req));
        }
        break;
    }
    case INJECT_SIG:
        me->inject = Q_EVT_CAST(InjectEvt)->count;
        status = Q_HANDLED();
        break;
#ifdef QPF_FAULTS
    case FAULT_SPIN_SIG:
        me->spin_end = plat_time_cycles() + Q_EVT_CAST(InjectEvt)->count * (plat_time_hz() / 1000U);
        QACTIVE_POST(&me->super, &l_spin, me);
        status = Q_HANDLED();
        break;
    case FAULT_SPIN2_SIG:
        if ((int32_t)(plat_time_cycles() - me->spin_end) < 0) {
            QACTIVE_POST(&me->super, &l_spin, me);
        }
        status = Q_HANDLED();
        break;
#endif
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}

static QState Bus_uninit(Bus * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(me);
    Q_UNUSED_PAR(e);
    return Q_SUPER(&Bus_active);
}

static QState Bus_ready(Bus * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(me);
    Q_UNUSED_PAR(e);
    return Q_SUPER(&Bus_active);
}

static QState Bus_writing(Bus * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case BUS_POLL_SIG: {
        plat_status_t st = sdcard_write_poll(&me->sd, &me->w, WRITE_POLL_SLICE);

        if (st == PLAT_OK && me->w.done == 0U) {
            QACTIVE_POST(&me->super, &l_busPoll, me);
            status = Q_HANDLED();
        } else {
            status = Q_TRAN(finish(me, st, BUS_STEP_WRITE));
        }
        break;
    }
    case BUS_REQ_SIG:
        if (Q_EVT_CAST(BusReqEvt)->op == BUS_OP_SPI_STATUS) {
            status = Q_SUPER(&Bus_active);
        } else {
            bool const deferred = QActive_defer(&me->super, &me->deferQ, e);

            Q_ASSERT(deferred);
            status = Q_HANDLED();
        }
        break;
    default:
        status = Q_SUPER(&Bus_active);
        break;
    }
    return status;
}

static QState Bus_fault(Bus * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->retry, RETRY_TICKS, 0U);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        (void)QTimeEvt_disarm(&me->retry);
        status = Q_HANDLED();
        break;
    case BUS_REQ_SIG: {
        BusReqEvt const * const req = Q_EVT_CAST(BusReqEvt);

        if (req->op == BUS_OP_SPI_STATUS) {
            status = Q_SUPER(&Bus_active);
        } else {
            begin(me, req);
            reply(me, PLAT_ERR_BUS, step_of(req->op));
            (void)QActive_recall(&me->super, &me->deferQ);
            status = Q_HANDLED();
        }
        break;
    }
    case BUS_RETRY_SIG:
        if (do_init(me) == PLAT_OK) {
            me->fails = 0U;
            QACTIVE_PUBLISH(&l_busOk, &me->super);
            status = Q_TRAN(idle_state(me));
        } else {
            status = Q_TRAN(&Bus_fault);
        }
        break;
    default:
        status = Q_SUPER(&Bus_active);
        break;
    }
    return status;
}
