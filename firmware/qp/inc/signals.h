#ifndef SIGNALS_H
#define SIGNALS_H

#include "qpc.h"

enum AppSignals {
    SENSOR_FAULT_SIG = Q_USER_SIG,
    SENSOR_OK_SIG,
    BUS_FAULT_SIG,
    BUS_OK_SIG,
    MAX_PUB_SIG,

    SENSOR_TICK_SIG,
    SAMPLE_READY_SIG,
    ADC_REQ_SIG,
    SENSOR_RESYNC_SIG,
    INJECT_SIG,

    BTN_EDGE_SIG,
    CTRL_REQ_SIG,

    LOG_NOTE_SIG,
    LOG_REQ_SIG,
    LOGGER_POLL_SIG,
    LOGGER_RETRY_SIG,

    BUS_REQ_SIG,
    BUS_DONE_SIG,
    BUS_POLL_SIG,
    BUS_RETRY_SIG,

    PRINT_SIG,
    PRINT_DONE_SIG,
    TX_STEP_SIG,

    RX_NOTIFY_SIG,
    CONSOLE_TMO_SIG,

    LOAD_REQ_SIG,
    LOAD_SLICE_SIG,
    LOAD_PASS_SIG,
    LOAD_DONE_SIG,

    MAX_SIG
};

#endif /* SIGNALS_H */
