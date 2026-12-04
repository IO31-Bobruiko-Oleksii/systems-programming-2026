#include "qpc.h"
#include "app.h"
#include "events.h"
#include "logger.h"
#include "plat_button.h"
#include "plat_probe.h"
#include "plat_pwm.h"
#include "plat_time.h"
#include "qp_app.h"
#include "servo.h"
#include "signals.h"
#include "tracker.h"

Q_DEFINE_THIS_MODULE("controller")


typedef struct {
    QActive       super;
    tracker_t     tracker;
    servo_t       servo[2];
    uint32_t      track_runs;
    uint32_t      track_errors;
    uint32_t      button_last;
    uint32_t      button_edges;
    uint32_t      button_accepted;
    uint32_t      button_ignored;
    uint16_t      raw[TRACKER_SENSORS];
    plat_status_t pwm_init;
    plat_status_t button_init;
    uint8_t       faulted;
} Controller;

static Controller l_ctrl;
QActive * const AO_Controller = &l_ctrl.super;

static QState Controller_initial(Controller * const me, QEvt const * const e);
static QState Controller_active(Controller * const me, QEvt const * const e);
static QState Controller_auto(Controller * const me, QEvt const * const e);
static QState Controller_tracking(Controller * const me, QEvt const * const e);
static QState Controller_parked(Controller * const me, QEvt const * const e);
static QState Controller_stowed(Controller * const me, QEvt const * const e);
static QState Controller_fault(Controller * const me, QEvt const * const e);

void Controller_ctor(void)
{
    QActive_ctor(&l_ctrl.super, Q_STATE_CAST(&Controller_initial));
}

static plat_status_t apply_servos(Controller * const me)
{
    plat_status_t az = me->pwm_init;
    plat_status_t tilt;

    if (az != PLAT_OK) {
        return az;
    }
    az = servo_set_angle(&me->servo[0], (int16_t)me->tracker.az);
    tilt = servo_set_angle(&me->servo[1], (int16_t)me->tracker.tilt);
    return (az != PLAT_OK) ? az : tilt;
}

static uint8_t result_flags(tracker_result_t r)
{
    uint8_t flags = 0U;

    if (r.az_changed != 0U) {
        flags |= LOGGER_F_AZ;
    }
    if (r.tilt_changed != 0U) {
        flags |= LOGGER_F_TILT;
    }
    if (r.parked_now != 0U) {
        flags |= LOGGER_F_PARK;
    }
    return flags;
}

static void log_note(Controller * const me, uint8_t flags)
{
    LogNoteEvt *n;
    unsigned i;

    if (flags == 0U) {
        return;
    }
    n = Q_NEW_X(LogNoteEvt, 0U, LOG_NOTE_SIG);
    if (n == (LogNoteEvt *)0) {
        bsp_count_add(CNT_LOG_DROPPED, 1U);
        return;
    }
    n->t_ms = bsp_ms();
    for (i = 0U; i < TRACKER_SENSORS; i++) {
        n->raw[i] = me->raw[i];
    }
    n->az = (uint8_t)me->tracker.az;
    n->tilt = (uint8_t)me->tracker.tilt;
    n->flags = flags;
    QACTIVE_POST(AO_Logger, &n->super, me);
}

static QStateHandler resume_target(Controller const * const me)
{
    if (me->tracker.stowed != 0U) {
        return Q_STATE_CAST(&Controller_stowed);
    }
    return (me->tracker.parked != 0U) ? Q_STATE_CAST(&Controller_parked)
                                      : Q_STATE_CAST(&Controller_tracking);
}

static void process_sample(Controller * const me, SampleReadyEvt const * const sr)
{
    tracker_result_t moved;
    plat_status_t st;
    unsigned i;

#ifdef QPF_CTL30
    {
        const uint32_t n30 = (plat_time_hz() / 1000U) * 30U;
        const uint32_t t30 = plat_time_cycles();

        while ((uint32_t)(plat_time_cycles() - t30) < n30) {
        }
    }
#endif

    for (i = 0U; i < TRACKER_SENSORS; i++) {
        me->raw[i] = sr->raw[i];
    }
    moved = tracker_update(&me->tracker, sr->raw);
    st = apply_servos(me);
    me->track_runs++;
    if (st != PLAT_OK) {
        me->track_errors++;
    }
    bsp_meter_add(STAT_TRACK, plat_time_cycles() - sr->t_start);
    plat_probe_clear(PLAT_PROBE_T2);
    log_note(me, result_flags(moved));
}

static int handle_button(Controller * const me)
{
    uint32_t first = 0U;
    uint32_t count;
    uint32_t hz;
    uint32_t lockout;
    uint32_t slack;
    uint32_t since;
    uint32_t now;
    uint32_t cycles;
    tracker_result_t moved;
    plat_status_t st;

    bsp_btn_ack();
    count = plat_button_take(&first);
    if (count == 0U) {
        return 0;
    }
    hz = plat_time_hz();
    lockout = (hz / 1000U) * APP_STOW_LOCKOUT_MS;
    slack = (hz / 1000U) * APP_STAMP_SLACK_MS;
    me->button_edges += count;
    since = first - me->button_last + slack;
    if (me->button_accepted != 0U && since < lockout + slack) {
        me->button_ignored += count;
        return 0;
    }
    me->button_accepted++;
    me->button_ignored += count - 1U;
    me->button_last = first;
    plat_probe_set(PLAT_PROBE_EVENT);
    moved = tracker_stow(&me->tracker);
    st = apply_servos(me);
    now = plat_time_cycles();
    plat_probe_clear(PLAT_PROBE_EVENT);
    cycles = now - first;
    if (st != PLAT_OK) {
        (void)Uart_say((QActive *)0, "EVT stow FAIL status=%d", (int)st);
        return 1;
    }
    bsp_meter_add(STAT_STOW, cycles);
    (void)Uart_say((QActive *)0, "EVT stow t_us=%lu lat_us=%lu",
                   (unsigned long)perf_cycles_to_us(first, hz),
                   (unsigned long)perf_cycles_to_us(cycles, hz));
    log_note(me, (uint8_t)(result_flags(moved) | LOGGER_F_STOW));
    return 1;
}

static void reply_track(Controller const * const me, CtrlReqEvt const * const req)
{
    tracker_t const * const t = &me->tracker;

    (void)Uart_sayLast(req->done_to,
                   "CMD track OK az=%u tilt=%u band=%u zero=%u,%u parked=%u stowed=%u dark=%u"
                   " runs=%lu missed=%lu errors=%lu",
                   (unsigned)t->az, (unsigned)t->tilt, (unsigned)t->deadband,
                   (unsigned)t->zero_az, (unsigned)t->zero_tilt, (unsigned)t->parked,
                   (unsigned)t->stowed, (unsigned)t->dark_count, (unsigned long)me->track_runs,
                   (unsigned long)bsp_count_get(CNT_MISSED), (unsigned long)me->track_errors);
}

static void reply_servo(Controller * const me, CtrlReqEvt const * const req)
{
    uint32_t ch = req->a;
    plat_status_t st = me->pwm_init;

    if (st == PLAT_OK) {
        st = servo_set_angle(&me->servo[ch - 1U], (int16_t)req->b);
    }
    if (st != PLAT_OK) {
        (void)Uart_failStatus(req->done_to, "servo", (int)st);
        return;
    }
    if (ch == 1U) {
        me->tracker.az = (uint8_t)req->b;
    } else {
        me->tracker.tilt = (uint8_t)req->b;
    }
    (void)Uart_sayLast(req->done_to, "CMD servo OK ch=%u angle=%u pulse_us=%u",
                   (unsigned)ch, (unsigned)req->b, (unsigned)me->servo[ch - 1U].pulse_us);
}

static void reply_servo_check(Controller * const me, CtrlReqEvt const * const req)
{
    unsigned idx = (unsigned)req->variant;
    plat_status_t st = me->pwm_init;

    if (st == PLAT_OK) {
        st = servo_set_angle(&me->servo[idx], SERVO_NEUTRAL_DEG);
    }
    if (st != PLAT_OK) {
        (void)Uart_sayBad(req->done_to, "SELFTEST servo%u FAIL status=%d", idx + 1U,
                       (int)st);
        return;
    }
    (void)Uart_say(req->done_to, "SELFTEST servo%u OK pulse_us=%u", idx + 1U,
                   (unsigned)me->servo[idx].pulse_us);
}

static QStateHandler handle_request(Controller * const me, CtrlReqEvt const * const req)
{
    QStateHandler next = (QStateHandler)0;
    plat_status_t st;

    switch (req->id) {
    case CTRL_TRACK:
        reply_track(me, req);
        break;
    case CTRL_BUTTON:
        if (me->button_init != PLAT_OK) {
            (void)Uart_failStatus(req->done_to, "button", (int)me->button_init);
        } else {
            (void)Uart_sayLast(req->done_to,
                           "CMD button OK edges=%lu accepted=%lu ignored=%lu",
                           (unsigned long)me->button_edges, (unsigned long)me->button_accepted,
                           (unsigned long)me->button_ignored);
        }
        break;
    case CTRL_STOW:
        (void)tracker_stow(&me->tracker);
        st = apply_servos(me);
        if (st != PLAT_OK) {
            (void)Uart_failStatus(req->done_to, "stow", (int)st);
        } else {
            (void)Uart_sayLast(req->done_to, "CMD stow OK az=%u tilt=%u",
                           (unsigned)me->tracker.az, (unsigned)me->tracker.tilt);
        }
        if (me->faulted == 0U) {
            next = Q_STATE_CAST(&Controller_stowed);
        }
        break;
    case CTRL_RESUME:
        tracker_resume(&me->tracker);
        (void)Uart_sayLast(req->done_to, "CMD resume OK");
        if (me->faulted == 0U) {
            next = Q_STATE_CAST(&Controller_tracking);
        }
        break;
    case CTRL_DEADBAND:
        if (tracker_set_deadband(&me->tracker, req->a) != PLAT_OK) {
            (void)Uart_failReason(req->done_to, "deadband", "range");
        } else {
            (void)Uart_sayLast(req->done_to, "CMD deadband OK value=%u",
                           (unsigned)me->tracker.deadband);
        }
        break;
    case CTRL_ZERO:
        if (tracker_set_zero(&me->tracker, req->a, req->b) != PLAT_OK) {
            (void)Uart_failReason(req->done_to, "zero", "range");
            break;
        }
        st = apply_servos(me);
        if (st != PLAT_OK) {
            (void)Uart_failStatus(req->done_to, "zero", (int)st);
        } else {
            (void)Uart_sayLast(req->done_to, "CMD zero OK az=%u tilt=%u",
                           (unsigned)me->tracker.zero_az, (unsigned)me->tracker.zero_tilt);
        }
        break;
    case CTRL_SERVO:
        reply_servo(me, req);
        break;
    case CTRL_SERVO_CHECK:
        reply_servo_check(me, req);
        break;
    default:
        Q_ERROR();
        break;
    }
    return next;
}

static QState Controller_initial(Controller * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->pwm_init = plat_pwm_init();
    if (me->pwm_init == PLAT_OK) {
        me->pwm_init = servo_init(&me->servo[0], PLAT_PWM_CH_SERVO1);
    }
    if (me->pwm_init == PLAT_OK) {
        me->pwm_init = servo_init(&me->servo[1], PLAT_PWM_CH_SERVO2);
    }
    tracker_init(&me->tracker);
    me->button_init = bsp_btn_start();
    QActive_subscribe(&me->super, SENSOR_FAULT_SIG);
    QActive_subscribe(&me->super, SENSOR_OK_SIG);
    return Q_TRAN(&Controller_tracking);
}

static QState Controller_active(Controller * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case BTN_EDGE_SIG:
        if (handle_button(me) != 0 && me->faulted == 0U) {
            status = Q_TRAN(&Controller_stowed);
        } else {
            status = Q_HANDLED();
        }
        break;
    case CTRL_REQ_SIG: {
        QStateHandler next = handle_request(me, Q_EVT_CAST(CtrlReqEvt));

        status = (next != (QStateHandler)0) ? Q_TRAN(next) : Q_HANDLED();
        break;
    }
    case SENSOR_FAULT_SIG:
        me->faulted = 1U;
        status = Q_TRAN(&Controller_fault);
        break;
    case SAMPLE_READY_SIG:
        plat_probe_clear(PLAT_PROBE_T2);
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}

static QState Controller_auto(Controller * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(me);
    Q_UNUSED_PAR(e);
    return Q_SUPER(&Controller_active);
}

static QState Controller_tracking(Controller * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SAMPLE_READY_SIG:
        process_sample(me, Q_EVT_CAST(SampleReadyEvt));
        status = (me->tracker.parked != 0U) ? Q_TRAN(&Controller_parked) : Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Controller_auto);
        break;
    }
    return status;
}

static QState Controller_parked(Controller * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SAMPLE_READY_SIG:
        process_sample(me, Q_EVT_CAST(SampleReadyEvt));
        status = (me->tracker.parked == 0U) ? Q_TRAN(&Controller_tracking) : Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Controller_auto);
        break;
    }
    return status;
}

static QState Controller_stowed(Controller * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SAMPLE_READY_SIG:
        process_sample(me, Q_EVT_CAST(SampleReadyEvt));
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Controller_active);
        break;
    }
    return status;
}

static QState Controller_fault(Controller * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SENSOR_OK_SIG:
        me->faulted = 0U;
        status = Q_TRAN(resume_target(me));
        break;
    default:
        status = Q_SUPER(&Controller_active);
        break;
    }
    return status;
}
