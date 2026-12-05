#ifdef QP_SDPROBE

#include <stddef.h>
#include <stdint.h>
#include "fmt.h"
#include "perf.h"
#include "plat_time.h"
#include "plat_uart.h"
#include "sdcard.h"

#define EOL            "\r\n"
#define PROBE_BLOCK    16000U
#define FAR_BLOCK      20000U
#define SLICE_BYTES    8U
#define RUNS           3U
#define MAX_STEPS      100000U

static uint32_t s_slice_n;
static uint32_t s_slice_min = UINT32_MAX;
static uint32_t s_slice_max;
static uint64_t s_slice_sum;
static sdcard_t s_sd;
static uint8_t  s_block[SDCARD_BLOCK_SIZE];

static uint32_t to_us(uint32_t cycles)
{
    return perf_cycles_to_us(cycles, plat_time_hz());
}

static void wait_us(uint32_t us)
{
    uint32_t need = us * (plat_time_hz() / 1000000U);
    uint32_t t0 = plat_time_cycles();

    while ((uint32_t)(plat_time_cycles() - t0) < need) {
    }
}

static void emit(const char *text, size_t len)
{
    size_t done = 0U;

    while (done < len) {
        size_t n = len - done;
        uint32_t t0;

        if (n > SLICE_BYTES) {
            n = SLICE_BYTES;
        }
        t0 = plat_time_cycles();
        (void)plat_uart_write((const uint8_t *)text + done, n);
        if (n == SLICE_BYTES) {
            uint32_t d = plat_time_cycles() - t0;

            s_slice_n++;
            s_slice_sum += d;
            if (d < s_slice_min) {
                s_slice_min = d;
            }
            if (d > s_slice_max) {
                s_slice_max = d;
            }
        }
        done += n;
    }
}

#define SAY(...) \
    do { \
        char l_[128]; \
        int n_ = fmt_snprintf(l_, sizeof l_, __VA_ARGS__); \
        if (n_ >= (int)sizeof l_) { \
            n_ = (int)sizeof l_ - 1; \
        } \
        if (n_ > 0) { \
            emit(l_, (size_t)n_); \
        } \
    } while (0)

static void fill_block(unsigned seed)
{
    unsigned i;

    for (i = 0U; i < SDCARD_BLOCK_SIZE; i++) {
        s_block[i] = (uint8_t)(i + seed);
    }
}

static void test_init(void)
{
    unsigned run;

    for (run = 1U; run <= RUNS; run++) {
        uint32_t t0 = plat_time_cycles();
        plat_status_t st = sdcard_init(&s_sd);
        uint32_t us = to_us(plat_time_cycles() - t0);

        SAY("PROBE init run=%u st=%d type=%d us=%lu" EOL, run, (int)st, (int)s_sd.type,
            (unsigned long)us);
    }
}

static void test_read(void)
{
    unsigned run;

    for (run = 1U; run <= 5U; run++) {
        uint32_t t0 = plat_time_cycles();
        plat_status_t st = sdcard_read_block(&s_sd, 0U, s_block);
        uint32_t us = to_us(plat_time_cycles() - t0);

        SAY("PROBE read run=%u st=%d sig=%02X%02X us=%lu" EOL, run, (int)st, (unsigned)s_block[510],
            (unsigned)s_block[511], (unsigned long)us);
    }
}

static void test_write_block(void)
{
    unsigned run;

    for (run = 1U; run <= RUNS; run++) {
        uint32_t t0;
        plat_status_t st;
        uint32_t us;

        fill_block(run);
        t0 = plat_time_cycles();
        st = sdcard_write_block(&s_sd, PROBE_BLOCK, s_block);
        us = to_us(plat_time_cycles() - t0);
        SAY("PROBE wblock run=%u st=%d us=%lu" EOL, run, (int)st, (unsigned long)us);
    }
}

static void write_run(const char *mode, unsigned burst, uint32_t pace_us, unsigned run)
{
    sdcard_write_t w;
    plat_status_t st;
    uint32_t t0;
    uint32_t t1;
    uint32_t start_cycles;
    uint32_t busy_cycles;
    uint32_t step_max = 0U;
    uint32_t steps = 0U;

    fill_block(run);
    t0 = plat_time_cycles();
    st = sdcard_write_start(&s_sd, PROBE_BLOCK, s_block, &w);
    t1 = plat_time_cycles();
    start_cycles = t1 - t0;
    while (st == PLAT_OK && w.done == 0U && steps < MAX_STEPS) {
        uint32_t s0 = plat_time_cycles();
        uint32_t d;

        st = sdcard_write_poll(&s_sd, &w, burst);
        d = plat_time_cycles() - s0;
        if (d > step_max) {
            step_max = d;
        }
        steps++;
        if (st == PLAT_OK && w.done == 0U && pace_us != 0U) {
            wait_us(pace_us);
        }
    }
    busy_cycles = plat_time_cycles() - t1;
    SAY("PROBE write mode=%s run=%u st=%d start_us=%lu busy_us=%lu polls=%u steps=%lu"
        " step_max_us=%lu pace_us=%lu" EOL,
        mode, run, (int)st, (unsigned long)to_us(start_cycles), (unsigned long)to_us(busy_cycles),
        (unsigned)w.polls, (unsigned long)steps, (unsigned long)to_us(step_max),
        (unsigned long)pace_us);
}

static void test_write_modes(void)
{
    unsigned run;

    for (run = 1U; run <= RUNS; run++) {
        write_run("tight16", 16U, 0U, run);
    }
    for (run = 1U; run <= RUNS; run++) {
        write_run("paced16", 16U, 1000U, run);
    }
    for (run = 1U; run <= RUNS; run++) {
        write_run("paced1", 1U, 1000U, run);
    }
}

static void test_range(void)
{
    static const uint32_t blocks[] = { 8192U, 16000U, 16383U, 16384U, 20000U, 32768U, 65536U };
    unsigned i;
    uint32_t t0;
    plat_status_t st;

    for (i = 0U; i < sizeof blocks / sizeof blocks[0]; i++) {
        t0 = plat_time_cycles();
        st = sdcard_read_block(&s_sd, blocks[i], s_block);
        SAY("PROBE range op=read block=%lu st=%d us=%lu" EOL, (unsigned long)blocks[i], (int)st,
            (unsigned long)to_us(plat_time_cycles() - t0));
    }
    fill_block(7U);
    t0 = plat_time_cycles();
    st = sdcard_write_block(&s_sd, FAR_BLOCK, s_block);
    SAY("PROBE range op=write block=%lu st=%d us=%lu" EOL, (unsigned long)FAR_BLOCK, (int)st,
        (unsigned long)to_us(plat_time_cycles() - t0));
    t0 = plat_time_cycles();
    st = sdcard_write_block(&s_sd, PROBE_BLOCK, s_block);
    SAY("PROBE range op=write block=%lu st=%d us=%lu" EOL, (unsigned long)PROBE_BLOCK, (int)st,
        (unsigned long)to_us(plat_time_cycles() - t0));
}

void qp_sdprobe(void)
{
    SAY("PROBE BEGIN core_hz=%lu" EOL, (unsigned long)plat_time_hz());
    test_init();
    test_read();
    test_write_block();
    test_write_modes();
    test_range();
    SAY("PROBE uart8 n=%lu min_us=%lu avg_us=%lu max_us=%lu" EOL, (unsigned long)s_slice_n,
        (unsigned long)to_us(s_slice_min),
        (unsigned long)((s_slice_n != 0U) ? to_us((uint32_t)(s_slice_sum / s_slice_n)) : 0U),
        (unsigned long)to_us(s_slice_max));
    SAY("PROBE DONE" EOL);
}

#else

typedef int qp_sdprobe_not_built;

#endif /* QP_SDPROBE */
