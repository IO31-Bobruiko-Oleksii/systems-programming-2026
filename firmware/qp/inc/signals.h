#ifndef SIGNALS_H
#define SIGNALS_H

#include "qpc.h"

enum AppSignals {
    PULSE_TIMEOUT_SIG = Q_USER_SIG,
    PULSE_REPORT_SIG,
    MAX_SIG
};

#endif /* SIGNALS_H */