#include <string.h>
#include "qpc.h"
#include "app.h"
#include "events.h"
#include "fmt.h"
#include "perf.h"
#include "plat_mem.h"
#include "plat_time.h"
#include "plat_uart.h"
#include "qp_app.h"
#include "sdcard.h"
#include "signals.h"

#define MAX_ARGS           4U
#define SELFTEST_VERSION   1U
#define RX_DRAIN_MAX       64U
#define TMO_SELFTEST_MS    1000U
#ifdef QPF_TMO_MS
#define TMO_CMD_MS         QPF_TMO_MS
#else
#define TMO_CMD_MS         5000U
#endif
#define INJECT_MAX         60000U
#define NAME_MAX_CHARS     11U
#define DEFER_LEN          2U

typedef enum { WAIT_NONE = 0, WAIT_SD_INIT, WAIT_SD_READ, WAIT_SD_WRITE } wait_t;
typedef enum { REP_STATS = 0, REP_TASKS, REP_LOAD, REP_QSTAT } report_t;

typedef struct {
    QActive         super;
    QEQueue         deferQ;
    QEvtPtr         deferSto[DEFER_LEN];
    QTimeEvt        tmo;
    bsp_task_snap_t snap;
    uint32_t        rep_window_ms;
    uint32_t        rep_busy_ms;
    uint32_t        rep_load_pm;
    uint32_t        load_us;
    uint32_t        load_ms;
    uint32_t        t_ready;
    uint32_t        arg;
    plat_status_t   rx_init;
    char            line[APP_LINE_MAX + 1U];
    char            work[APP_LINE_MAX + 1U];
    char            name[NAME_MAX_CHARS + 1U];
    uint8_t         line_len;
    uint8_t         line_overflow;
    uint8_t         is_cmd;
    uint8_t         passed;
    uint8_t         step;
    uint8_t         wait;
    uint8_t         report;
} Console;

static Console l_console;
QActive * const AO_Console = &l_console.super;

static const QEvt l_rxAgain = QEVT_INITIALIZER(RX_NOTIFY_SIG);

static QState Console_initial(Console * const me, QEvt const * const e);
static QState Console_active(Console * const me, QEvt const * const e);
static QState Console_selftest(Console * const me, QEvt const * const e);
static QState Console_adcCheck(Console * const me, QEvt const * const e);
static QState Console_spiCheck(Console * const me, QEvt const * const e);
static QState Console_sdCheck(Console * const me, QEvt const * const e);
static QState Console_servo1Check(Console * const me, QEvt const * const e);
static QState Console_servo2Check(Console * const me, QEvt const * const e);
static QState Console_summary(Console * const me, QEvt const * const e);
static QState Console_idle(Console * const me, QEvt const * const e);
static QState Console_waitReply(Console * const me, QEvt const * const e);
static QState Console_reporting(Console * const me, QEvt const * const e);

void Console_ctor(void)
{
    Console * const me = &l_console;

    QActive_ctor(&me->super, Q_STATE_CAST(&Console_initial));
    QTimeEvt_ctorX(&me->tmo, &me->super, CONSOLE_TMO_SIG, 0U);
    QEQueue_init(&me->deferQ, me->deferSto, DEFER_LEN);
    bsp_defer_register("Console", &me->deferQ);
}

static void arm_tmo(Console * const me, uint32_t ms)
{
    QTimeEvt_armX(&me->tmo, BSP_MS_TO_TICKS(ms), 0U);
}

static void disarm_tmo(Console * const me)
{
    (void)QTimeEvt_disarm(&me->tmo);
}

static unsigned tokenize(char *line, char *argv[], unsigned max)
{
    unsigned argc = 0U;
    char *p = line;

    while (argc < max) {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }
    return argc;
}

static int parse_uint(const char *s, uint32_t max, uint32_t *out)
{
    uint32_t v = 0U;

    if (*s == '\0') {
        return -1;
    }
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s > '9') {
            return -1;
        }
        if (v > (UINT32_MAX - (uint32_t)(*s - '0')) / 10U) {
            return -1;
        }
        v = v * 10U + (uint32_t)(*s - '0');
    }
    if (v > max) {
        return -1;
    }
    *out = v;
    return 0;
}

static const char *sd_type_name(unsigned t)
{
    switch ((sd_type_t)t) {
    case SD_TYPE_V1:    return "V1";
    case SD_TYPE_V2:    return "V2";
    case SD_TYPE_V2_HC: return "V2HC";
    default:            return "NONE";
    }
}

static const char *step_name(unsigned s)
{
    switch (s) {
    case BUS_STEP_INIT:  return "init";
    case BUS_STEP_READ:  return "read";
    default:             return "write";
    }
}

static void post_adc(Console * const me, uint8_t variant)
{
    AdcReqEvt *r = Q_NEW_X(AdcReqEvt, 0U, ADC_REQ_SIG);

    if (r != (AdcReqEvt *)0) {
        r->done_to = &me->super;
        r->variant = variant;
        QACTIVE_POST(AO_Sensor, &r->super, me);
    }
}

static void post_ctrl(Console * const me, uint8_t id, uint8_t variant, uint32_t a, uint32_t b)
{
    CtrlReqEvt *r = Q_NEW_X(CtrlReqEvt, 0U, CTRL_REQ_SIG);

    if (r != (CtrlReqEvt *)0) {
        r->done_to = &me->super;
        r->id = id;
        r->variant = variant;
        r->a = a;
        r->b = b;
        QACTIVE_POST(AO_Controller, &r->super, me);
    }
}

static void post_bus(Console * const me, uint8_t op, uint32_t block, uint8_t win_len)
{
    BusReqEvt *r = Q_NEW_X(BusReqEvt, 0U, BUS_REQ_SIG);

    if (r != (BusReqEvt *)0) {
        r->replyTo = &me->super;
        r->data = (const uint8_t *)0;
        r->block = block;
        r->win_off = 0U;
        r->win_len = win_len;
        r->op = op;
        QACTIVE_POST(AO_Bus, &r->super, me);
    }
}

static void post_log(Console * const me, uint8_t id, uint32_t n)
{
    LogReqEvt *r = Q_NEW_X(LogReqEvt, 0U, LOG_REQ_SIG);

    if (r != (LogReqEvt *)0) {
        r->done_to = &me->super;
        r->id = id;
        r->n = n;
        QACTIVE_POST(AO_Logger, &r->super, me);
    }
}

static void post_load(Console * const me, uint8_t id, uint32_t us, uint32_t ms)
{
    LoadReqEvt *r = Q_NEW_X(LoadReqEvt, 0U, LOAD_REQ_SIG);

    if (r != (LoadReqEvt *)0) {
        r->done_to = &me->super;
        r->id = id;
        r->us = us;
        r->ms = ms;
        QACTIVE_POST(AO_Capture, &r->super, me);
    }
}

static void post_inject(QActive *ao, uint16_t count)
{
    InjectEvt *r = Q_NEW_X(InjectEvt, 0U, INJECT_SIG);

    if (r != (InjectEvt *)0) {
        r->count = count;
        QACTIVE_POST(ao, &r->super, AO_Console);
    }
}

static void say_stat(Console * const me, bsp_stat_t id)
{
    perf_stat_t s;
    char buf[96];

    bsp_meter_get(id, &s);
    (void)perf_stat_format(&s, plat_time_hz(), buf, sizeof buf);
    (void)Uart_say(&me->super, "%s", buf);
}

static void say_loop(Console * const me)
{
    perf_stat_t s;
    char buf[96];

    perf_stat_init(&s, "loop");
    (void)perf_stat_format(&s, plat_time_hz(), buf, sizeof buf);
    (void)Uart_say(&me->super, "%s", buf);
}

static void snapshot_load(Console * const me)
{
    bsp_load_snapshot(&me->rep_window_ms, &me->rep_busy_ms, &me->rep_load_pm);
}

static void say_load(Console * const me)
{
    (void)Uart_say(&me->super, "STAT load window_ms=%lu busy_ms=%lu load_pm=%lu",
                   (unsigned long)me->rep_window_ms, (unsigned long)me->rep_busy_ms,
                   (unsigned long)me->rep_load_pm);
}

static void say_count(Console * const me)
{
    perf_stat_t late;

    bsp_meter_get(STAT_LATE, &late);
    (void)Uart_say(&me->super,
                   "STAT count runs=%lu missed=%lu rx_bytes=%lu rx_errors=%lu passes=0",
                   (unsigned long)late.count, (unsigned long)bsp_count_get(CNT_MISSED),
                   (unsigned long)bsp_count_get(CNT_RX_BYTES),
                   (unsigned long)bsp_count_get(CNT_RX_ERRORS));
}

static void say_rx(Console * const me)
{
    plat_uart_rx_info_t ri;
    uint32_t avg = 0U;

    if (plat_uart_rx_info(&ri) != PLAT_OK) {
        (void)Uart_say(&me->super, "STAT rx FAIL init=%d", (int)me->rx_init);
        return;
    }
    if (ri.isr_n != 0U) {
        avg = ri.isr_sum / ri.isr_n;
    }
    (void)Uart_say(&me->super,
                   "STAT rx init=%d dropped=%lu ring_max=%lu errors=%lu isr_n=%lu isr_avg=%lu"
                   " isr_max=%lu",
                   (int)me->rx_init, (unsigned long)ri.dropped, (unsigned long)ri.high,
                   (unsigned long)ri.errors, (unsigned long)ri.isr_n, (unsigned long)avg,
                   (unsigned long)ri.isr_max);
}

static void say_mem(Console * const me)
{
    plat_mem_info_t mi;
    plat_status_t st = plat_mem_info(&mi);

    if (st != PLAT_OK) {
        (void)Uart_say(&me->super, "STAT mem FAIL status=%d", (int)st);
        return;
    }
    (void)Uart_say(&me->super,
                   "STAT mem ram=%lu static=%lu heap_used=%lu heap_res=%lu stack_used=%lu"
                   " stack_res=%lu stack_free=%lu",
                   (unsigned long)mi.ram_total, (unsigned long)mi.static_used,
                   (unsigned long)mi.heap_used, (unsigned long)mi.heap_reserved,
                   (unsigned long)mi.stack_used, (unsigned long)mi.stack_reserved,
                   (unsigned long)mi.stack_free);
}

static void report_qstat(Console * const me)
{
    unsigned n = bsp_qstat_count();

    if (me->step < n) {
        bsp_qrow_t r;

        bsp_qstat_row(me->step, &r);
        (void)Uart_say(&me->super, "%s %s %s=%lu/%lu", r.kind, r.name, r.label,
                       (unsigned long)r.val, (unsigned long)r.len);
    } else if (me->step == n) {
        (void)Uart_say(&me->super, "LOST lines=%lu logs=%lu",
                       (unsigned long)bsp_count_get(CNT_PRINT_DROPPED),
                       (unsigned long)bsp_count_get(CNT_LOG_DROPPED));
    } else {
        (void)Uart_sayLast(&me->super, "CMD qstat OK count=%u", n);
    }
}

static void report_next(Console * const me)
{
    unsigned step = me->step;

    if (me->report == REP_QSTAT) {
        report_qstat(me);
    } else if (me->report != REP_TASKS) {
        switch (step) {
        case 0U:  say_loop(me); break;
        case 1U:  say_stat(me, STAT_SENSE); break;
        case 2U:  say_stat(me, STAT_TRACK); break;
        case 3U:  say_stat(me, STAT_LATE); break;
        case 4U:  say_stat(me, STAT_PERIOD); break;
        case 5U:  say_stat(me, STAT_CMD); break;
        case 6U:  say_stat(me, STAT_LOGFLUSH); break;
        case 7U:  say_stat(me, STAT_STOW); break;
        case 8U:  say_load(me); break;
        case 9U:  say_count(me); break;
        case 10U: say_rx(me); break;
        case 11U: say_mem(me); break;
#ifdef QPF_BUSCLI
        case 12U: say_stat(me, STAT_BUSWAIT); break;
#endif
        default:
            if (me->report == REP_LOAD) {
                (void)Uart_sayLast(&me->super, "EVT load done us=%lu ms=%lu",
                               (unsigned long)me->load_us, (unsigned long)me->load_ms);
            } else {
                (void)Uart_sayLast(&me->super, "CMD stats OK");
            }
            break;
        }
    } else {
        unsigned n = bsp_task_count();

        if (step < n) {
            bsp_task_row_t row;

            bsp_task_row(step, &me->snap, &row);
            (void)Uart_say(&me->super,
                           "STAT task name=%s prio=%u run_us=%lu cpu_pm=%lu stack=%lu peak=%lu",
                           row.name, (unsigned)row.prio, (unsigned long)row.run_us,
                           (unsigned long)row.cpu_pm, (unsigned long)row.stack,
                           (unsigned long)row.peak);
        } else if (step == n) {
            (void)Uart_say(&me->super,
                           "STAT os tick_hz=%lu ticks=%lu switches=%lu log_dropped=%lu",
                           (unsigned long)BSP_TICK_HZ, (unsigned long)me->snap.ticks,
                           (unsigned long)me->snap.switches,
                           (unsigned long)bsp_count_get(CNT_LOG_DROPPED));
        } else {
            (void)Uart_sayLast(&me->super, "CMD tasks OK count=%u", n);
        }
    }
}

static int drain(Console * const me)
{
    uint32_t bytes = 0U;
    uint32_t errors = 0U;
    int ready = 0;

    while (bytes + errors < RX_DRAIN_MAX && ready == 0) {
        uint8_t b;
        plat_status_t st = plat_uart_read_byte(&b, 0U);

        if (st == PLAT_ERR_BUS) {
            errors++;
            continue;
        }
        if (st != PLAT_OK) {
            break;
        }
        bytes++;
        if (b == (uint8_t)'\r' || b == (uint8_t)'\n') {
            if (me->line_overflow != 0U) {
                (void)Uart_failReason((QActive *)0, "?", "too-long");
            } else if (me->line_len > 0U) {
                me->line[me->line_len] = '\0';
                me->t_ready = plat_time_cycles();
                ready = 1;
            }
            me->line_len = 0U;
            me->line_overflow = 0U;
        } else if (me->line_len < APP_LINE_MAX) {
            me->line[me->line_len++] = (char)b;
        } else {
            me->line_overflow = 1U;
        }
    }
    if (bytes != 0U) {
        bsp_count_add(CNT_RX_BYTES, bytes);
    }
    if (errors != 0U) {
        bsp_count_add(CNT_RX_ERRORS, errors);
    }
    if (ready == 0 && bytes + errors >= RX_DRAIN_MAX) {
        QACTIVE_POST(&me->super, &l_rxAgain, me);
    }
    return ready;
}

static QState reply_now(Console * const me, uint8_t ok, const char *text)
{
    (void)Uart_sayEx(&me->super, 1U, ok, "%s", text);
    return Q_TRAN(&Console_waitReply);
}

static QState fail(Console * const me, const char *cmd, const char *why)
{
    (void)Uart_failReason(&me->super, cmd, why);
    return Q_TRAN(&Console_waitReply);
}

static QState cmd_servo(Console * const me, unsigned argc, char *argv[])
{
    uint32_t ch;
    uint32_t angle;

    if (argc != 3U || parse_uint(argv[1], UINT32_MAX, &ch) != 0 || (ch != 1U && ch != 2U) ||
        parse_uint(argv[2], UINT32_MAX, &angle) != 0) {
        return fail(me, "servo", "usage");
    }
    if (angle > (uint32_t)180U) {
        return fail(me, "servo", "range");
    }
    post_ctrl(me, CTRL_SERVO, 0U, ch, angle);
    return Q_TRAN(&Console_waitReply);
}

static QState cmd_sd(Console * const me, unsigned argc, char *argv[])
{
    uint32_t block;

    if (argc == 2U && strcmp(argv[1], "init") == 0) {
        me->wait = WAIT_SD_INIT;
        post_bus(me, BUS_OP_INIT, 0U, 0U);
    } else if (argc == 3U && strcmp(argv[1], "read") == 0) {
        if (parse_uint(argv[2], UINT32_MAX, &block) != 0) {
            return fail(me, "sd-read", "usage");
        }
        me->wait = WAIT_SD_READ;
        me->arg = block;
        post_bus(me, BUS_OP_READ, block, 16U);
    } else if (argc == 3U && strcmp(argv[1], "write") == 0) {
        if (parse_uint(argv[2], UINT32_MAX, &block) != 0) {
            return fail(me, "sd-write", "usage");
        }
        if (block < APP_SD_WRITE_MIN_BLOCK) {
            return fail(me, "sd-write", "protected");
        }
        me->wait = WAIT_SD_WRITE;
        me->arg = block;
        post_bus(me, BUS_OP_WRITE_FILL, block, 0U);
    } else {
        return fail(me, "sd", "usage");
    }
    return Q_TRAN(&Console_waitReply);
}

#ifdef QPF_FAULTS
static const char l_faultNames[] = "qflood\0qfloodx\0isr\0isrx\0spin";

static void post_fault(unsigned k, uint32_t n)
{
    if (k >= 4U) {
        InjectEvt *r = Q_NEW_X(InjectEvt, 0U, FAULT_SPIN_SIG);

        if (r != (InjectEvt *)0) {
            r->count = (uint16_t)n;
            QACTIVE_POST(AO_Bus, &r->super, AO_Console);
        }
    } else if (k >= 2U) {
        bsp_fault_isr((uint16_t)n, (uint8_t)(k - 2U));
    } else {
        InjectEvt *r = Q_NEW_X(InjectEvt, 0U, FAULT_QFLOOD_SIG + k);

        if (r != (InjectEvt *)0) {
            r->count = (uint16_t)n;
            QACTIVE_POST(AO_Sensor, &r->super, AO_Console);
        }
    }
}
#endif

static QState cmd_inject(Console * const me, unsigned argc, char *argv[])
{
    uint32_t n;
#ifdef QPF_FAULTS
    unsigned k = 0U;
    const char *fp = l_faultNames;

    if (argc == 3U) {
        while (k < 5U && strcmp(argv[1], fp) != 0) {
            fp += strlen(fp) + 1U;
            k++;
        }
        if (k < 5U && parse_uint(argv[2], INJECT_MAX, &n) == 0) {
            post_fault(k, n);
            (void)Uart_sayLast(&me->super, "CMD inject OK target=%s count=%lu", argv[1],
                           (unsigned long)n);
            return Q_TRAN(&Console_waitReply);
        }
    }
#endif

    if (argc != 3U || parse_uint(argv[2], INJECT_MAX, &n) != 0 ||
        (strcmp(argv[1], "sensor") != 0 && strcmp(argv[1], "bus") != 0)) {
        return fail(me, "inject", "usage");
    }
    post_inject((argv[1][0] == 's') ? AO_Sensor : AO_Bus, (uint16_t)n);
    (void)Uart_sayLast(&me->super, "CMD inject OK target=%s count=%lu", argv[1],
                   (unsigned long)n);
    return Q_TRAN(&Console_waitReply);
}

static QState cmd_log(Console * const me, unsigned argc, char *argv[])
{
    uint32_t n = 0U;
    uint8_t id;

    if (argc == 1U) {
        id = (uint8_t)LOG_STATUS;
    } else if (argc == 2U && strcmp(argv[1], "on") == 0) {
        id = (uint8_t)LOG_ON;
    } else if (argc == 2U && strcmp(argv[1], "off") == 0) {
        id = (uint8_t)LOG_OFF;
    } else if (argc == 2U && strcmp(argv[1], "flush") == 0) {
        id = (uint8_t)LOG_FLUSH;
    } else if (argc == 3U && strcmp(argv[1], "get") == 0) {
        if (parse_uint(argv[2], UINT32_MAX, &n) != 0) {
            return fail(me, "log-get", "usage");
        }
        id = (uint8_t)LOG_GET;
    } else {
        return fail(me, "log", "usage");
    }
    post_log(me, id, n);
    return Q_TRAN(&Console_waitReply);
}

static QState cmd_load(Console * const me, unsigned argc, char *argv[])
{
    uint32_t us;
    uint32_t ms;

    if (argc == 1U) {
        post_load(me, (uint8_t)LOAD_STATUS, 0U, 0U);
        return Q_TRAN(&Console_waitReply);
    }
    if (argc != 3U || parse_uint(argv[1], UINT32_MAX, &us) != 0 ||
        parse_uint(argv[2], UINT32_MAX, &ms) != 0) {
        return fail(me, "load", "usage");
    }
    if (us > APP_LOAD_MAX_US || ms == 0U || ms > APP_LOAD_MAX_MS) {
        return fail(me, "load", "range");
    }
    post_load(me, (uint8_t)LOAD_RUN, us, ms);
    return Q_TRAN(&Console_waitReply);
}

static QState cmd_stats(Console * const me, unsigned argc, char *argv[])
{
    if (argc > 2U || (argc == 2U && strcmp(argv[1], "reset") != 0)) {
        return fail(me, "stats", "usage");
    }
    if (argc == 2U) {
        bsp_meter_reset();
        return reply_now(me, 1U, "CMD stats-reset OK");
    }
    me->report = REP_STATS;
    return Q_TRAN(&Console_reporting);
}

enum {
    C_HELP, C_SELFTEST, C_ADC, C_SERVO, C_SD, C_TRACK, C_DEADBAND, C_ZERO, C_STOW, C_RESUME,
    C_BUTTON, C_STATS, C_TASKS, C_QSTAT, C_INJECT, C_TIME, C_LOG, C_LOAD, C_UNKNOWN
};

static const char l_cmdNames[] =
    "help\0selftest\0adc\0servo\0sd\0track\0deadband\0zero\0stow\0resume\0button\0stats\0"
    "tasks\0qstat\0inject\0time\0log\0load";

static unsigned cmd_id(const char *name)
{
    const char *p = l_cmdNames;
    unsigned id = 0U;

    while (id < (unsigned)C_UNKNOWN && strcmp(name, p) != 0) {
        p += strlen(p) + 1U;
        id++;
    }
    return id;
}

static QState dispatch(Console * const me)
{
    char *argv[MAX_ARGS];
    unsigned argc;
    uint32_t a = 0U;
    uint32_t b = 0U;

    strcpy(me->work, me->line);
    argc = tokenize(me->work, argv, MAX_ARGS);
    if (argc == 0U) {
        return Q_HANDLED();
    }
    strncpy(me->name, argv[0], NAME_MAX_CHARS);
    me->name[NAME_MAX_CHARS] = '\0';
    me->wait = WAIT_NONE;

    switch (cmd_id(argv[0])) {
#ifndef QP_SLIM
    case C_HELP:
        return reply_now(me, 1U,
            "CMD help OK commands=help,selftest,adc,servo,sd,time,track,deadband,zero,stow,resume,"
            "button,log,stats,load");
    case C_SELFTEST:
        me->is_cmd = 1U;
        return Q_TRAN(&Console_adcCheck);
    case C_ADC:
        post_adc(me, ADC_CMD);
        break;
    case C_SERVO:
        return cmd_servo(me, argc, argv);
#endif
    case C_SD:
        return cmd_sd(me, argc, argv);
    case C_TRACK:
        post_ctrl(me, CTRL_TRACK, 0U, 0U, 0U);
        break;
#ifndef QP_SLIM
    case C_DEADBAND:
        if (argc != 2U || parse_uint(argv[1], UINT32_MAX, &a) != 0) {
            return fail(me, "deadband", "usage");
        }
        post_ctrl(me, CTRL_DEADBAND, 0U, a, 0U);
        break;
    case C_ZERO:
        if (argc != 3U || parse_uint(argv[1], UINT32_MAX, &a) != 0 ||
            parse_uint(argv[2], UINT32_MAX, &b) != 0) {
            return fail(me, "zero", "usage");
        }
        post_ctrl(me, CTRL_ZERO, 0U, a, b);
        break;
#endif
    case C_STOW:
        post_ctrl(me, CTRL_STOW, 0U, 0U, 0U);
        break;
    case C_RESUME:
        post_ctrl(me, CTRL_RESUME, 0U, 0U, 0U);
        break;
    case C_BUTTON:
        post_ctrl(me, CTRL_BUTTON, 0U, 0U, 0U);
        break;
    case C_STATS:
        return cmd_stats(me, argc, argv);
    case C_TASKS:
        me->report = REP_TASKS;
        return Q_TRAN(&Console_reporting);
    case C_QSTAT:
        me->report = REP_QSTAT;
        return Q_TRAN(&Console_reporting);
    case C_INJECT:
        return cmd_inject(me, argc, argv);
#ifndef QP_SLIM
    case C_TIME:
        post_load(me, (uint8_t)LOAD_TIME, 0U, 0U);
        break;
#endif
    case C_LOG:
        return cmd_log(me, argc, argv);
    case C_LOAD:
        return cmd_load(me, argc, argv);
    default:
        (void)Uart_failReason(&me->super, argv[0], "unknown");
        break;
    }
    return Q_TRAN(&Console_waitReply);
}

static void bus_reply(Console * const me, BusDoneEvt const * const bd)
{
    static const char hex[] = "0123456789ABCDEF";
    char first16[2U * 16U + 1U];
    unsigned i;

    switch (me->wait) {
    case WAIT_SD_INIT:
        if (bd->status != (uint8_t)PLAT_OK) {
            (void)Uart_failStatus(&me->super, "sd-init", (int)bd->status);
        } else {
            (void)Uart_sayLast(&me->super, "CMD sd-init OK type=%s",
                           sd_type_name(bd->type));
        }
        break;
    case WAIT_SD_READ:
        if (bd->status != (uint8_t)PLAT_OK) {
            (void)Uart_failStep(&me->super, "sd-read", step_name(bd->step), (int)bd->status);
            break;
        }
        for (i = 0U; i < 16U; i++) {
            uint8_t v = (i < bd->win_len) ? bd->win[i] : 0U;

            first16[2U * i] = hex[v >> 4];
            first16[2U * i + 1U] = hex[v & 0x0FU];
        }
        first16[sizeof first16 - 1U] = '\0';
        (void)Uart_sayLast(&me->super, "CMD sd-read OK block=%lu sig=%02X%02X first16=%s",
                       (unsigned long)me->arg, (unsigned)bd->sig[0], (unsigned)bd->sig[1],
                       first16);
        break;
    case WAIT_SD_WRITE:
        if (bd->status != (uint8_t)PLAT_OK) {
            (void)Uart_failStep(&me->super, "sd-write", step_name(bd->step), (int)bd->status);
        } else {
            (void)Uart_sayLast(&me->super, "CMD sd-write OK block=%lu us=%lu",
                           (unsigned long)me->arg, (unsigned long)bd->us);
        }
        break;
    default:
        break;
    }
}

static QState Console_initial(Console * const me, QEvt const * const e)
{
    Q_UNUSED_PAR(e);
    me->rx_init = bsp_rx_start();
    QActive_subscribe(&me->super, SENSOR_FAULT_SIG);
    QActive_subscribe(&me->super, SENSOR_OK_SIG);
    QActive_subscribe(&me->super, BUS_FAULT_SIG);
    QActive_subscribe(&me->super, BUS_OK_SIG);
    me->is_cmd = 0U;
#ifdef QPF_NOSELFTEST
    return Q_TRAN(&Console_idle);
#else
    return Q_TRAN(&Console_adcCheck);
#endif
}

static QState Console_active(Console * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case SENSOR_FAULT_SIG:
        (void)Uart_say((QActive *)0, "EVT sensor fault");
        status = Q_HANDLED();
        break;
    case SENSOR_OK_SIG:
        (void)Uart_say((QActive *)0, "EVT sensor ok");
        status = Q_HANDLED();
        break;
    case BUS_FAULT_SIG:
        (void)Uart_say((QActive *)0, "EVT bus fault");
        status = Q_HANDLED();
        break;
    case BUS_OK_SIG:
        (void)Uart_say((QActive *)0, "EVT bus ok");
        status = Q_HANDLED();
        break;
    case RX_NOTIFY_SIG:
        status = Q_HANDLED();
        break;
    case LOAD_DONE_SIG:
        if (!QActive_defer(&me->super, &me->deferQ, e)) {
            bsp_count_add(CNT_PRINT_DROPPED, 1U);
        }
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&QHsm_top);
        break;
    }
    return status;
}

static QState Console_selftest(Console * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        me->passed = 0U;
        (void)Uart_say((QActive *)0, "SELFTEST BEGIN version=%u", SELFTEST_VERSION);
        status = Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Console_active);
        break;
    }
    return status;
}

static QState check_common(Console * const me, QEvt const * const e, QStateHandler next,
                           const char *name)
{
    QState status;

    switch (e->sig) {
    case Q_EXIT_SIG:
        disarm_tmo(me);
        status = Q_HANDLED();
        break;
    case PRINT_DONE_SIG:
        if (Q_EVT_CAST(PrintDoneEvt)->ok != 0U) {
            me->passed++;
        }
        status = Q_TRAN(next);
        break;
    case CONSOLE_TMO_SIG:
        (void)Uart_say((QActive *)0, "SELFTEST %s FAIL reason=timeout", name);
        status = Q_TRAN(next);
        break;
    default:
        status = Q_SUPER(&Console_selftest);
        break;
    }
    return status;
}

static QState Console_adcCheck(Console * const me, QEvt const * const e)
{
    if (e->sig == Q_ENTRY_SIG) {
        arm_tmo(me, TMO_SELFTEST_MS);
        post_adc(me, ADC_SELFTEST);
        return Q_HANDLED();
    }
    return check_common(me, e, Q_STATE_CAST(&Console_spiCheck), "adc");
}

static QState Console_spiCheck(Console * const me, QEvt const * const e)
{
    switch (e->sig) {
    case Q_ENTRY_SIG:
        arm_tmo(me, TMO_SELFTEST_MS);
        post_bus(me, BUS_OP_SPI_STATUS, 0U, 0U);
        return Q_HANDLED();
    case BUS_DONE_SIG: {
        BusDoneEvt const * const bd = Q_EVT_CAST(BusDoneEvt);

        if (bd->status != (uint8_t)PLAT_OK) {
            (void)Uart_sayBad(&me->super, "SELFTEST spi FAIL status=%d", (int)bd->status);
        } else {
            (void)Uart_say(&me->super, "SELFTEST spi OK");
        }
        return Q_HANDLED();
    }
    default:
        return check_common(me, e, Q_STATE_CAST(&Console_sdCheck), "spi");
    }
}

static QState Console_sdCheck(Console * const me, QEvt const * const e)
{
    switch (e->sig) {
    case Q_ENTRY_SIG:
        arm_tmo(me, TMO_SELFTEST_MS);
        post_bus(me, BUS_OP_READ, 0U, 0U);
        return Q_HANDLED();
    case BUS_DONE_SIG: {
        BusDoneEvt const * const bd = Q_EVT_CAST(BusDoneEvt);

        if (bd->status != (uint8_t)PLAT_OK) {
            (void)Uart_sayBad(&me->super, "SELFTEST sd FAIL step=%s status=%d",
                           step_name(bd->step), (int)bd->status);
        } else if (bd->sig[0] != 0x55U || bd->sig[1] != 0xAAU) {
            (void)Uart_sayBad(&me->super, "SELFTEST sd FAIL step=signature sig=%02X%02X",
                           (unsigned)bd->sig[0], (unsigned)bd->sig[1]);
        } else {
            (void)Uart_say(&me->super, "SELFTEST sd OK type=%s sig=%02X%02X",
                           sd_type_name(bd->type), (unsigned)bd->sig[0], (unsigned)bd->sig[1]);
        }
        return Q_HANDLED();
    }
    default:
        return check_common(me, e, Q_STATE_CAST(&Console_servo1Check), "sd");
    }
}

static QState Console_servo1Check(Console * const me, QEvt const * const e)
{
    if (e->sig == Q_ENTRY_SIG) {
        arm_tmo(me, TMO_SELFTEST_MS);
        post_ctrl(me, CTRL_SERVO_CHECK, 0U, 0U, 0U);
        return Q_HANDLED();
    }
    return check_common(me, e, Q_STATE_CAST(&Console_servo2Check), "servo1");
}

static QState Console_servo2Check(Console * const me, QEvt const * const e)
{
    if (e->sig == Q_ENTRY_SIG) {
        arm_tmo(me, TMO_SELFTEST_MS);
        post_ctrl(me, CTRL_SERVO_CHECK, 1U, 0U, 0U);
        return Q_HANDLED();
    }
    return check_common(me, e, Q_STATE_CAST(&Console_summary), "servo2");
}

static QState Console_summary(Console * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG: {
        unsigned failed = (unsigned)APP_SELFTEST_CHECKS - me->passed;

        arm_tmo(me, TMO_SELFTEST_MS);
        if (me->is_cmd != 0U) {
            (void)Uart_say((QActive *)0,
                           "SELFTEST END total=%u passed=%u failed=%u",
                           (unsigned)APP_SELFTEST_CHECKS, (unsigned)me->passed, failed);
            (void)Uart_sayEx(&me->super, 1U, (failed == 0U) ? 1U : 0U,
                           "CMD selftest %s failed=%u", (failed == 0U) ? "OK" : "FAIL",
                           failed);
        } else {
            (void)Uart_sayLast(&me->super, "SELFTEST END total=%u passed=%u failed=%u",
                           (unsigned)APP_SELFTEST_CHECKS, (unsigned)me->passed, failed);
        }
        status = Q_HANDLED();
        break;
    }
    case Q_EXIT_SIG:
        disarm_tmo(me);
        status = Q_HANDLED();
        break;
    case PRINT_DONE_SIG:
        if (Q_EVT_CAST(PrintDoneEvt)->last != 0U) {
            if (me->is_cmd != 0U) {
                bsp_meter_add(STAT_CMD, plat_time_cycles() - me->t_ready);
                me->is_cmd = 0U;
            }
            status = Q_TRAN(&Console_idle);
        } else {
            status = Q_HANDLED();
        }
        break;
    case CONSOLE_TMO_SIG:
        me->is_cmd = 0U;
        status = Q_TRAN(&Console_idle);
        break;
    default:
        status = Q_SUPER(&Console_selftest);
        break;
    }
    return status;
}

static QState Console_idle(Console * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        QACTIVE_POST(&me->super, &l_rxAgain, me);
        (void)QActive_recall(&me->super, &me->deferQ);
        status = Q_HANDLED();
        break;
    case LOAD_DONE_SIG:
        me->load_us = Q_EVT_CAST(LoadDoneEvt)->us;
        me->load_ms = Q_EVT_CAST(LoadDoneEvt)->ms;
        me->report = REP_LOAD;
        strcpy(me->name, "load");
        status = Q_TRAN(&Console_reporting);
        break;
    case RX_NOTIFY_SIG:
        bsp_rx_ack();
        status = (drain(me) != 0) ? dispatch(me) : Q_HANDLED();
        break;
    default:
        status = Q_SUPER(&Console_active);
        break;
    }
    return status;
}

static QState Console_waitReply(Console * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        arm_tmo(me, TMO_CMD_MS);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        disarm_tmo(me);
        status = Q_HANDLED();
        break;
    case BUS_DONE_SIG:
        bus_reply(me, Q_EVT_CAST(BusDoneEvt));
        status = Q_HANDLED();
        break;
    case PRINT_DONE_SIG:
        if (Q_EVT_CAST(PrintDoneEvt)->last != 0U) {
            bsp_meter_add(STAT_CMD, plat_time_cycles() - me->t_ready);
            status = Q_TRAN(&Console_idle);
        } else {
            status = Q_HANDLED();
        }
        break;
    case CONSOLE_TMO_SIG:
        (void)Uart_failReason((QActive *)0, me->name, "timeout");
        status = Q_TRAN(&Console_idle);
        break;
    default:
        status = Q_SUPER(&Console_active);
        break;
    }
    return status;
}

static QState Console_reporting(Console * const me, QEvt const * const e)
{
    QState status;

    switch (e->sig) {
    case Q_ENTRY_SIG:
        me->step = 0U;
        if (me->report == REP_TASKS) {
            bsp_task_snapshot(&me->snap);
        } else {
            snapshot_load(me);
        }
        arm_tmo(me, TMO_CMD_MS);
        report_next(me);
        status = Q_HANDLED();
        break;
    case Q_EXIT_SIG:
        disarm_tmo(me);
        status = Q_HANDLED();
        break;
    case PRINT_DONE_SIG:
        if (Q_EVT_CAST(PrintDoneEvt)->last != 0U) {
            if (me->report != REP_LOAD) {
                bsp_meter_add(STAT_CMD, plat_time_cycles() - me->t_ready);
            }
            status = Q_TRAN(&Console_idle);
        } else {
            me->step++;
            report_next(me);
            status = Q_HANDLED();
        }
        break;
    case CONSOLE_TMO_SIG:
        (void)Uart_failReason((QActive *)0, me->name, "timeout");
        status = Q_TRAN(&Console_idle);
        break;
    default:
        status = Q_SUPER(&Console_active);
        break;
    }
    return status;
}
