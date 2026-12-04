#include "qpc.h"
#include "app.h"
#include "events.h"
#include "plat_adc.h"
#include "plat_probe.h"
#include "plat_spi.h"
#include "plat_time.h"
#include "pots.h"
#include "qp_app.h"
#include "signals.h"

#define SENSOR_PERIOD_TICKS  BSP_MS_TO_TICKS(APP_TRACK_PERIOD_MS)
#define SENSOR_FAULT_AFTER   3U

typedef struct {
    QActive       super;
    QTimeEvt      tick;
    pots_t        pots;
    plat_status_t adc_init;
    uint32_t      base;
    uint32_t      grid_n;
    uint32_t      last_start;
#ifdef QPF_BUSCLI
    uint32_t      t_probe;
#endif
    uint16_t      inject;
    uint8_t       fails;
    uint8_t       have_base;
    uint8_t       have_last;
} Sensor;

static Sensor l_sensor;
QActive * const AO_Sensor = &l_sensor.super;

static const QEvt l_sensorFault = QEVT_INITIALIZER(SENSOR_FAULT_SIG);
static const QEvt l_sensorOk = QEVT_INITIALIZER(SENSOR_OK_SIG);

static QState Sensor_initial(Sensor * const me, QEvt const * const e);
static QState Sensor_active(Sensor * const me, QEvt const * const e);
static QState Sensor_ok(Sensor * const me, QEvt const * const e);
static QState Sensor_degraded(Sensor * const me, QEvt const * const e);
static QState Sensor_fault(Sensor * const me, QEvt const * const e);

void Sensor_ctor(void)
{
    Sensor * const me = &l_sensor;

    QActive_ctor(&me->super, Q_STATE_CAST(&Sensor_initial));
    QTimeEvt_ctorX(&me->tick, &me->super, SENSOR_TICK_SIG, 0U);
}

static QState Sensor_initial(Sensor * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->adc_init = plat_adc_init();
    me->fails = 0U;
    me->have_base = 0U;
    me->have_last = 0U;
    me->inject = 0U;
    QTimeEvt_armX(&me->tick, SENSOR_PERIOD_TICKS, SENSOR_PERIOD_TICKS);
    return Q_TRAN(&Sensor_ok);
}

static plat_status_t read_all(Sensor * const me, int *at)
{
    *at = -1;
    if (me->adc_init != PLAT_OK) {
        return me->adc_init;
    }
    return pots_read_all(&me->pots, at);
}

static void answer_adc(Sensor * const me, AdcReqEvt const * const req)
{
    const char *kind = (req->variant == ADC_SELFTEST) ? "SELFTEST" : "CMD";
    const uint8_t last = (req->variant == ADC_SELFTEST) ? 0U : 1U;
    int at;
    plat_status_t st = read_all(me, &at);

    if (st != PLAT_OK) {
        (void)Uart_sayEx(req->done_to, last, 0U, "%s adc FAIL status=%d at=%d", kind, (int)st, at);
        return;
    }
    (void)Uart_sayEx(req->done_to, last, 1U, "%s adc OK raw=%u,%u,%u,%u", kind,
                   (unsigned)me->pots.raw[0], (unsigned)me->pots.raw[1],
                   (unsigned)me->pots.raw[2], (unsigned)me->pots.raw[3]);
}

static int sample(Sensor * const me, uint32_t *t_start)
{
    const uint32_t per_tick = plat_time_hz() / BSP_TICK_HZ;
    uint32_t now = plat_time_cycles();
    uint32_t nominal;
    uint32_t late;
    uint32_t t_read;
    plat_status_t st;
    int at;

    plat_probe_set(PLAT_PROBE_T2);
    *t_start = now;
    if (me->have_base == 0U) {
        me->base = now - (now % per_tick);
        me->grid_n = 0U;
        me->have_base = 1U;
    }
    nominal = me->base + me->grid_n * SENSOR_PERIOD_TICKS * per_tick;
    me->grid_n++;
    late = now - nominal;
    if ((int32_t)late < 0) {
        late = 0U;
    }
    bsp_meter_add(STAT_LATE, late);
    if (me->have_last != 0U) {
        bsp_meter_add(STAT_PERIOD, now - me->last_start);
    }
    me->last_start = now;
    me->have_last = 1U;

    if (me->inject != 0U) {
        me->inject--;
        return 0;
    }
#if defined(QPF_MUTEX)
    {
        uint32_t t_w = plat_time_cycles();
        uint8_t tx = 0xFFU;
        uint8_t rx = 0U;

        bsp_bus_lock();
        (void)plat_spi_transfer(&tx, &rx, 1U);
        bsp_bus_unlock();
        bsp_meter_add(STAT_BUSWAIT, plat_time_cycles() - t_w);
    }
#elif defined(QPF_BUSCLI)
    {
        BusReqEvt *r = Q_NEW_X(BusReqEvt, 0U, BUS_REQ_SIG);

        if (r != (BusReqEvt *)0) {
            r->replyTo = &me->super;
            r->data = (const uint8_t *)0;
            r->block = 0U;
            r->win_off = 0U;
            r->win_len = 0U;
            r->op = (uint8_t)BUS_OP_PROBE;
            me->t_probe = plat_time_cycles();
            QACTIVE_POST(AO_Bus, &r->super, me);
        }
    }
#endif
    t_read = plat_time_cycles();
    st = read_all(me, &at);
    if (st != PLAT_OK) {
        return 0;
    }
    bsp_meter_add(STAT_SENSE, plat_time_cycles() - t_read);
    return 1;
}

static void post_sample(Sensor * const me, uint32_t t_start)
{
    SampleReadyEvt *sr = Q_NEW_X(SampleReadyEvt, 0U, SAMPLE_READY_SIG);
    unsigned i;

    if (sr == (SampleReadyEvt *)0) {
        plat_probe_clear(PLAT_PROBE_T2);
        return;
    }
    sr->t_start = t_start;
    for (i = 0U; i < 4U; i++) {
        sr->raw[i] = me->pots.raw[i];
    }
    QACTIVE_POST(AO_Controller, &sr->super, me);
}

static QState Sensor_active(Sensor * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case ADC_REQ_SIG:
        answer_adc(me, Q_EVT_CAST(AdcReqEvt));
        status = Q_HANDLED();
        break;
    case INJECT_SIG:
        me->inject = Q_EVT_CAST(InjectEvt)->count;
        status = Q_HANDLED();
        break;
    case SENSOR_RESYNC_SIG:
        me->have_base = 0U;
        me->have_last = 0U;
        status = Q_HANDLED();
        break;
#if defined(QPF_BUSCLI) && !defined(QPF_MUTEX)
    case BUS_DONE_SIG:
        bsp_meter_add(STAT_BUSWAIT, plat_time_cycles() - me->t_probe);
        status = Q_HANDLED();
        break;
#endif
#ifdef QPF_FAULTS
    case FAULT_QFLOOD_SIG:
    case FAULT_QFLOODX_SIG: {
        static const QEvt flood = QEVT_INITIALIZER(LOGGER_POLL_SIG);
        uint16_t n = Q_EVT_CAST(InjectEvt)->count;

        while (n-- != 0U) {
            if (e->sig == (QSignal)FAULT_QFLOOD_SIG) {
                QACTIVE_POST(AO_Logger, &flood, me);
            } else if (!QACTIVE_POST_X(AO_Logger, &flood, 2U, me)) {
                bsp_count_add(CNT_LOG_DROPPED, 1U);
            }
        }
        status = Q_HANDLED();
        break;
    }
#endif
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}

static QState Sensor_ok(Sensor * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SENSOR_TICK_SIG: {
        uint32_t t_start;

        if (sample(me, &t_start) != 0) {
            post_sample(me, t_start);
            status = Q_HANDLED();
        } else {
            plat_probe_clear(PLAT_PROBE_T2);
            me->fails = 1U;
            status = Q_TRAN(&Sensor_degraded);
        }
        break;
    }
    default:
        status = Q_SUPER(&Sensor_active);
        break;
    }
    return status;
}

static QState Sensor_degraded(Sensor * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SENSOR_TICK_SIG: {
        uint32_t t_start;

        if (sample(me, &t_start) != 0) {
            me->fails = 0U;
            post_sample(me, t_start);
            status = Q_TRAN(&Sensor_ok);
        } else {
            plat_probe_clear(PLAT_PROBE_T2);
            me->fails++;
            if (me->fails >= SENSOR_FAULT_AFTER) {
                QACTIVE_PUBLISH(&l_sensorFault, &me->super);
                status = Q_TRAN(&Sensor_fault);
            } else {
                status = Q_HANDLED();
            }
        }
        break;
    }
    default:
        status = Q_SUPER(&Sensor_active);
        break;
    }
    return status;
}

static QState Sensor_fault(Sensor * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SENSOR_TICK_SIG: {
        uint32_t t_start;

        if (sample(me, &t_start) != 0) {
            me->fails = 0U;
            QACTIVE_PUBLISH(&l_sensorOk, &me->super);
            post_sample(me, t_start);
            status = Q_TRAN(&Sensor_ok);
        } else {
            plat_probe_clear(PLAT_PROBE_T2);
            status = Q_HANDLED();
        }
        break;
    }
    default:
        status = Q_SUPER(&Sensor_active);
        break;
    }
    return status;
}
