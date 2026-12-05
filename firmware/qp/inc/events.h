#ifndef EVENTS_H
#define EVENTS_H

#include <stdint.h>
#include "qpc.h"
#include "plat_status.h"
#include "signals.h"

#ifdef QP_HOST_TEST
#define POOL0_BYTES   48U
#define POOL1_BYTES   96U
#define POOL2_BYTES   192U
#else
#define POOL0_BYTES   24U
#define POOL1_BYTES   52U
#define POOL2_BYTES   144U
#endif
#ifdef QPF_POOL0_BLOCKS
#define POOL0_BLOCKS  QPF_POOL0_BLOCKS
#else
#define POOL0_BLOCKS  12U
#endif
#define POOL1_BLOCKS  4U
#define POOL2_BLOCKS  4U

#define PRINT_TEXT_MAX  128U
#define BUS_WIN_MAX     32U

enum { ADC_CMD = 0, ADC_SELFTEST = 1 };

enum {
    CTRL_TRACK = 1, CTRL_BUTTON, CTRL_STOW, CTRL_RESUME, CTRL_DEADBAND, CTRL_ZERO, CTRL_SERVO,
    CTRL_SERVO_CHECK
};

enum { BUS_OP_INIT = 1, BUS_OP_READ, BUS_OP_WRITE_FILL, BUS_OP_WRITE_DATA, BUS_OP_SPI_STATUS,
       BUS_OP_PROBE };

enum { BUS_STEP_NONE = 0, BUS_STEP_INIT, BUS_STEP_READ, BUS_STEP_WRITE };

enum { INJECT_SENSOR = 1, INJECT_BUS };

enum { LOG_ON = 1, LOG_OFF, LOG_STATUS, LOG_FLUSH, LOG_GET };

enum { LOAD_RUN = 1, LOAD_TIME, LOAD_STATUS };

typedef struct {
    QEvt     super;
    uint32_t t_start;
    uint16_t raw[4];
} SampleReadyEvt;

typedef struct {
    QEvt     super;
    QActive *done_to;
    uint8_t  variant;
} AdcReqEvt;

typedef struct {
    QEvt     super;
    uint16_t count;
} InjectEvt;

typedef struct {
    QEvt     super;
    QActive *done_to;
    uint8_t  id;
    uint8_t  variant;
    uint32_t a;
    uint32_t b;
} CtrlReqEvt;

typedef struct {
    QEvt           super;
    QActive       *replyTo;
    const uint8_t *data;
    uint32_t       block;
    uint16_t       win_off;
    uint8_t        op;
    uint8_t        win_len;
} BusReqEvt;

typedef struct {
    QEvt     super;
    uint32_t us; 
    uint8_t  status;
    uint8_t  op;
    uint8_t  type;
    uint8_t  step;
    uint8_t  win_len;
    uint8_t  sig[2];
    uint8_t  win[BUS_WIN_MAX];
} BusDoneEvt;

typedef struct {
    QEvt     super;
    uint32_t t_ms;
    uint16_t raw[4];
    uint8_t  az;
    uint8_t  tilt;
    uint8_t  flags;
} LogNoteEvt;

typedef struct {
    QEvt     super;
    QActive *done_to;
    uint32_t n;
    uint8_t  id;
} LogReqEvt;

typedef struct {
    QEvt     super;
    QActive *done_to;
    uint32_t us;
    uint32_t ms;
    uint8_t  id;
} LoadReqEvt;

typedef struct {
    QEvt     super;
    uint32_t us;
    uint32_t ms;
} LoadDoneEvt;

typedef struct {
    QEvt     super;
    QActive *done_to;
    uint8_t  last;
    uint8_t  ok;
    char     text[PRINT_TEXT_MAX];
} PrintEvt;

typedef struct {
    QEvt     super;
    uint8_t  last;
    uint8_t  ok;
} PrintDoneEvt;

Q_ASSERT_STATIC(sizeof(SampleReadyEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(AdcReqEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(InjectEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(CtrlReqEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(BusReqEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(PrintDoneEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(LogNoteEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(LogReqEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(LoadReqEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(LoadDoneEvt) <= POOL0_BYTES);
Q_ASSERT_STATIC(sizeof(BusDoneEvt) > POOL0_BYTES && sizeof(BusDoneEvt) <= POOL1_BYTES);
Q_ASSERT_STATIC(sizeof(PrintEvt) > POOL1_BYTES && sizeof(PrintEvt) <= POOL2_BYTES);

#endif /* EVENTS_H */
