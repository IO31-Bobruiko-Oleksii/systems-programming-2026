#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "minitest.h"
#include "events.h"
#include "fake_adc.h"
#include "fake_button.h"
#include "fake_mem.h"
#include "fake_probe.h"
#include "fake_pwm.h"
#include "fake_sdcard.h"
#include "fake_time.h"
#include "fake_uart.h"
#include "host_bsp.h"
#include "sdcard.h"
#include "qp_app.h"

#define EOL "\r\n"

#define HAS(text) \
    do { \
        mt_checks++; \
        if (strstr(fake_uart_output(), (text)) == NULL) { \
            mt_failures++; \
            printf("    FAIL %s:%d: output lacks \"%s\"\n      output: \"%s\"\n", __FILE__, \
                   __LINE__, (text), fake_uart_output()); \
        } \
    } while (0)

#define HAS_NOT(text) \
    do { \
        mt_checks++; \
        if (strstr(fake_uart_output(), (text)) != NULL) { \
            mt_failures++; \
            printf("    FAIL %s:%d: output has \"%s\"\n      output: \"%s\"\n", __FILE__, \
                   __LINE__, (text), fake_uart_output()); \
        } \
    } while (0)

#define OUT_IS(text) \
    do { \
        mt_checks++; \
        if (strcmp(fake_uart_output(), (text)) != 0) { \
            mt_failures++; \
            printf("    FAIL %s:%d: output differs\n      got:      \"%s\"\n      expected: \"%s\"\n", \
                   __FILE__, __LINE__, fake_uart_output(), (text)); \
        } \
    } while (0)

#define CHECK_STR_EQ(actual, expected) \
    do { \
        const char *a_ = (actual); \
        const char *e_ = (expected); \
        mt_checks++; \
        if (strcmp(a_, e_) != 0) { \
            mt_failures++; \
            printf("    FAIL %s:%d: text differs\n      got:      \"%s\"\n      expected: \"%s\"\n", \
                   __FILE__, __LINE__, a_, e_); \
        } \
    } while (0)

#define HAS_AFTER(returned, part) \
    do { \
        const char *r_ = (returned); \
        mt_checks++; \
        if (strstr(r_, (part)) == NULL) { \
            mt_failures++; \
            printf("    FAIL %s:%d: reply lacks \"%s\"\n      reply: \"%s\"\n", __FILE__, \
                   __LINE__, (part), r_); \
        } \
    } while (0)

static unsigned count_of(const char *text)
{
    const char *p = fake_uart_output();
    unsigned n = 0U;

    while ((p = strstr(p, text)) != NULL) {
        n++;
        p += strlen(text);
    }
    return n;
}

static void world(void)
{
    uint8_t blk[SDCARD_BLOCK_SIZE];
    size_t i;

    fake_uart_reset();
    fake_pwm_reset();
    fake_adc_reset();
    fake_sd_reset();
    fake_time_reset();
    fake_button_reset();
    fake_mem_reset();
    fake_probe_reset();
    fake_adc_set_raw(0U, 1025U);
    fake_adc_set_raw(1U, 2050U);
    fake_adc_set_raw(2U, 3074U);
    fake_adc_set_raw(3U, 4095U);
    for (i = 0U; i < sizeof blk; i++) {
        blk[i] = (uint8_t)(i * 7U + 3U);
    }
    blk[510] = 0x55U;
    blk[511] = 0xAAU;
    fake_sd_set_block(0U, blk);
}

static void boot(void)
{
    world();
    host_start();
    host_run();
}

static const char *cmd(const char *line)
{
    fake_uart_clear_output();
    host_type(line);
    return fake_uart_output();
}

#define L_BEGIN   "SELFTEST BEGIN version=1" EOL
#define L_ADC_OK  "SELFTEST adc OK raw=1025,2050,3074,4095" EOL
#define L_SPI_OK  "SELFTEST spi OK" EOL
#define L_SD_OK   "SELFTEST sd OK type=V2HC sig=55AA" EOL
#define L_SV1_OK  "SELFTEST servo1 OK pulse_us=1500" EOL
#define L_SV2_OK  "SELFTEST servo2 OK pulse_us=1500" EOL

static void boot_selftest_golden_output(void)
{
    boot();
    OUT_IS(L_BEGIN L_ADC_OK L_SPI_OK L_SD_OK L_SV1_OK L_SV2_OK
           "SELFTEST END total=5 passed=5 failed=0" EOL);
    CHECK_EQ(fake_pwm_calls(), 4);
}

static void boot_selftest_adc_failure_does_not_stop_the_others(void)
{
    world();
    fake_adc_fail_channel(2U, PLAT_ERR_TIMEOUT);
    host_start();
    host_run();
    OUT_IS(L_BEGIN "SELFTEST adc FAIL status=2 at=2" EOL L_SPI_OK L_SD_OK L_SV1_OK L_SV2_OK
           "SELFTEST END total=5 passed=4 failed=1" EOL);
}

static void boot_selftest_spi_failure_takes_the_card_with_it(void)
{
    world();
    fake_sd_fail_spi_init(PLAT_ERR_BUS);
    host_start();
    host_run();
    HAS("SELFTEST spi FAIL status=3" EOL);
    HAS("SELFTEST sd FAIL step=init status=3" EOL);
    HAS("SELFTEST END total=5 passed=3 failed=2" EOL);
}

static void boot_selftest_sd_without_signature(void)
{
    uint8_t blk[SDCARD_BLOCK_SIZE];

    memset(blk, 0, sizeof blk);
    world();
    fake_sd_set_block(0U, blk);
    host_start();
    host_run();
    HAS("SELFTEST sd FAIL step=signature sig=0000" EOL);
    HAS("SELFTEST END total=5 passed=4 failed=1" EOL);
}

static void selftest_command_prints_the_cmd_line_last(void)
{
    boot();
    cmd("selftest\r");
    OUT_IS(L_BEGIN L_ADC_OK L_SPI_OK L_SD_OK L_SV1_OK L_SV2_OK
           "SELFTEST END total=5 passed=5 failed=0" EOL "CMD selftest OK failed=0" EOL);
    fake_adc_fail_channel(1U, PLAT_ERR_BUS);
    cmd("selftest\r");
    HAS("SELFTEST adc FAIL status=3 at=1" EOL);
    HAS("CMD selftest FAIL failed=1" EOL);
}


static void commands_have_the_lr4_replies(void)
{
    boot();
    CHECK_STR_EQ(cmd("help\r"),
                 "CMD help OK commands=help,selftest,adc,servo,sd,time,track,deadband,zero,stow,"
                 "resume,button,log,stats,load" EOL);
    CHECK_STR_EQ(cmd("adc\r"), "CMD adc OK raw=1025,2050,3074,4095" EOL);
    fake_adc_fail_channel(2U, PLAT_ERR_TIMEOUT);
    CHECK_STR_EQ(cmd("adc\r"), "CMD adc FAIL status=2 at=2" EOL);
    CHECK_STR_EQ(cmd("servo 1 45\r"), "CMD servo OK ch=1 angle=45 pulse_us=1250" EOL);
    CHECK_STR_EQ(cmd("servo 2 180\r"), "CMD servo OK ch=2 angle=180 pulse_us=2000" EOL);
    CHECK_STR_EQ(cmd("servo 3 10\r"), "CMD servo FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("servo 1\r"), "CMD servo FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("servo 1 181\r"), "CMD servo FAIL reason=range" EOL);
    CHECK_STR_EQ(cmd("track\r"),
                 "CMD track OK az=45 tilt=180 band=100 zero=90,90 parked=0 stowed=0 dark=0"
                 " runs=0 missed=0 errors=0" EOL);
    CHECK_STR_EQ(cmd("deadband 50\r"), "CMD deadband OK value=50" EOL);
    CHECK_STR_EQ(cmd("deadband 5000\r"), "CMD deadband FAIL reason=range" EOL);
    CHECK_STR_EQ(cmd("deadband x\r"), "CMD deadband FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("zero 80 100\r"), "CMD zero OK az=80 tilt=100" EOL);
    CHECK_STR_EQ(cmd("zero 200 1\r"), "CMD zero FAIL reason=range" EOL);
    CHECK_STR_EQ(cmd("zero 1\r"), "CMD zero FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("stow\r"), "CMD stow OK az=80 tilt=100" EOL);
    HAS_AFTER(cmd("track\r"), "stowed=1");
    CHECK_STR_EQ(cmd("resume\r"), "CMD resume OK" EOL);
    HAS_AFTER(cmd("track\r"), "stowed=0");
    CHECK_STR_EQ(cmd("button\r"), "CMD button OK edges=0 accepted=0 ignored=0" EOL);
    CHECK_STR_EQ(cmd("heap\r"), "CMD heap FAIL reason=unknown" EOL);
    CHECK_STR_EQ(cmd("nonsense 1 2\r"), "CMD nonsense FAIL reason=unknown" EOL);
}

static void button_init_failure_is_reported(void)
{
    world();
    fake_button_fail_init(PLAT_ERR_BUS);
    host_start();
    host_run();
    CHECK_STR_EQ(cmd("button\r"), "CMD button FAIL status=3" EOL);
}

static void sd_commands(void)
{
    boot();
    CHECK_STR_EQ(cmd("sd init\r"), "CMD sd-init OK type=V2HC" EOL);
    CHECK_STR_EQ(cmd("sd read 0\r"),
                 "CMD sd-read OK block=0 sig=55AA first16=030A11181F262D343B424950575E656C" EOL);
    CHECK_STR_EQ(cmd("sd read x\r"), "CMD sd-read FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("sd write 100\r"), "CMD sd-write FAIL reason=protected" EOL);
    CHECK_STR_EQ(cmd("sd write\r"), "CMD sd FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("sd frob\r"), "CMD sd FAIL reason=usage" EOL);
    HAS_AFTER(cmd("sd write 9000\r"), "CMD sd-write OK block=9000 us=");
    CHECK_EQ(fake_sd_stored_index(), 9000);
    CHECK_EQ(fake_sd_stored_block()[0], 0x28);
    CHECK_STR_EQ(cmd("sd read 9000\r"),
                 "CMD sd-read OK block=9000 sig=2627 first16=28292A2B2C2D2E2F3031323334353637" EOL);
}

static void sd_write_in_slices_while_the_card_is_busy(void)
{
    boot();
    fake_sd_set_write_busy_polls(40U);
    HAS_AFTER(cmd("sd write 9000\r"), "CMD sd-write OK block=9000 us=");
    CHECK_EQ(fake_sd_write_count(), 1);
    fake_sd_set_write_busy_polls(100000U);
    HAS_AFTER(cmd("sd write 9001\r"), "CMD sd-write FAIL step=write status=2" EOL);
}

static void a_card_that_is_not_there(void)
{
    world();
    fake_sd_set_silent(1U);
    host_start();
    host_run();
    HAS("SELFTEST sd FAIL step=init status=" );
    HAS_AFTER(cmd("sd read 0\r"), "CMD sd-read FAIL step=init status=");
    HAS_AFTER(cmd("sd write 9000\r"), "CMD sd-write FAIL step=init status=");
    host_run();
    HAS("EVT bus fault" EOL);
}

static void receive_line_handling(void)
{
    char longline[80];

    boot();
    CHECK_STR_EQ(cmd("\r\n\r"), "");
    memset(longline, 'a', 60U);
    longline[60] = '\r';
    longline[61] = '\0';
    CHECK_STR_EQ(cmd(longline), "CMD ? FAIL reason=too-long" EOL);
    CHECK_STR_EQ(cmd("adc\rhelp\r"),
                 "CMD adc OK raw=1025,2050,3074,4095" EOL
                 "CMD help OK commands=help,selftest,adc,servo,sd,time,track,deadband,zero,stow,"
                 "resume,button,log,stats,load" EOL);
    fake_uart_feed_error();
    HAS_AFTER(cmd("adc\r"), "CMD adc OK");
    HAS_AFTER(cmd("stats\r"), "rx_errors=1 ");
}

static void a_burst_longer_than_one_drain_is_all_processed(void)
{
    char burst[200];
    unsigned i;

    boot();
    for (i = 0U; i < 40U; i++) {
        memcpy(&burst[i * 4U], "adc\r", 4U);
    }
    burst[160] = '\0';
    cmd(burst);
    CHECK_EQ(count_of("CMD adc OK"), 40);
    HAS_AFTER(cmd("stats\r"), "rx_bytes=166 ");
}

static void stats_report(void)
{
    boot();
    cmd("stats\r");
    HAS("STAT name=loop n=0 min_us=0 avg_us=0 max_us=0" EOL "STAT name=sense n=0 ");
    HAS("STAT name=track n=0 ");
    HAS("STAT name=late n=0 ");
    HAS("STAT name=period n=0 ");
    HAS("STAT name=cmd n=0 ");
    HAS("STAT name=logflush n=0 ");
    HAS("STAT name=stow n=0 ");
    HAS("STAT load window_ms=0 busy_ms=0 load_pm=0" EOL);
    HAS("STAT count runs=0 missed=0 rx_bytes=");
    HAS("STAT rx init=0 dropped=0 ring_max=0 errors=0 isr_n=0 isr_avg=0 isr_max=0" EOL);
    HAS("STAT mem ram=");
    HAS("CMD stats OK" EOL);
    CHECK_EQ(count_of("STAT "), 12);
    CHECK_STR_EQ(cmd("stats reset\r"), "CMD stats-reset OK" EOL);
    CHECK_STR_EQ(cmd("stats foo\r"), "CMD stats FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("stats reset extra\r"), "CMD stats FAIL reason=usage" EOL);
}

static void tasks_report(void)
{
    boot();
    cmd("tasks\r");
    HAS("STAT task name=Sensor prio=7 ");
    HAS("STAT task name=Logger prio=2 ");
    HAS("STAT task name=Capture prio=1 ");
    HAS("STAT task name=IDLE prio=0 ");
    HAS("STAT os tick_hz=1000 ticks=0 switches=7 log_dropped=0" EOL);
    HAS_NOT("STAT qp");
    HAS("CMD tasks OK count=8" EOL);
}

static unsigned value_of(const char *label)
{
    const char *p = strstr(fake_uart_output(), label);

    return (p == NULL) ? 9999U : (unsigned)strtoul(p + strlen(label), NULL, 10);
}

static void qstat_report(void)
{
    boot();
    cmd("qstat\r");
    HAS("QUEUE Sensor max_used=");
    HAS("/8" EOL "QUEUE Control max_used=");
    HAS("/16" EOL "QUEUE Bus max_used=");
    HAS("/8" EOL "QUEUE Uart max_used=");
    HAS("/8" EOL "QUEUE Logger max_used=");
    HAS("/16" EOL "QUEUE Capture max_used=");
    HAS("/8" EOL "QUEUE Console max_used=");
    HAS("/16" EOL "DEFER Bus min_free=");
    HAS("/5" EOL "DEFER Uart min_free=");
    HAS("/5" EOL "DEFER Console min_free=");
    HAS("/3" EOL "DEFER Logger min_free=");
    HAS("/9" EOL "POOL 1 min_free=");
    HAS("/12" EOL "POOL 2 min_free=");
    HAS("/4" EOL "POOL 3 min_free=");
    HAS("/4" EOL "LOST lines=0 logs=0" EOL);
    HAS("CMD qstat OK count=14" EOL);
    CHECK_EQ(count_of(EOL), 16);
}

static void qstat_follows_the_load(void)
{
    unsigned console_max;
    unsigned pool2_min;

    boot();
    cmd("sd read 0\r");
    cmd("log on\r");
    host_advance_ms(500U);
    cmd("qstat\r");
    console_max = value_of("QUEUE Console max_used=");
    pool2_min = value_of("POOL 2 min_free=");
    CHECK(console_max >= 1U && console_max <= 16U);
    CHECK(value_of("QUEUE Sensor max_used=") >= 1U);
    CHECK(value_of("QUEUE Bus max_used=") >= 1U);
    CHECK(pool2_min >= 1U && pool2_min <= 4U);
    CHECK(value_of("DEFER Logger min_free=") <= 9U);
    HAS("LOST lines=0 logs=0" EOL);
}

static void the_tracker_follows_the_light_every_50_ms(void)
{
    boot();
    fake_adc_set_raw(0U, 1000U);
    fake_adc_set_raw(1U, 3000U);
    fake_adc_set_raw(2U, 1000U);
    fake_adc_set_raw(3U, 3000U);
    host_advance_ms(500U);
    HAS_AFTER(cmd("track\r"), "az=100 tilt=90 band=100 zero=90,90 parked=0 stowed=0 dark=0 runs=10 "
                              "missed=0 errors=0" EOL);
    cmd("stats\r");
    HAS("STAT name=sense n=10 ");
    HAS("STAT name=track n=10 ");
    HAS("STAT name=late n=10 ");
    HAS("STAT name=period n=9 min_us=50000 avg_us=50000 max_us=50000" EOL);
    HAS("STAT count runs=10 missed=0 ");
    CHECK_EQ(fake_probe_sets(PLAT_PROBE_T2), 10);
    CHECK_EQ(fake_probe_level(PLAT_PROBE_T2), 0);
}

static void the_dark_parks_the_heliostat_after_20_samples(void)
{
    boot();
    fake_adc_set_raw(0U, 10U);
    fake_adc_set_raw(1U, 10U);
    fake_adc_set_raw(2U, 10U);
    fake_adc_set_raw(3U, 10U);
    cmd("zero 70 110\r");
    host_advance_ms(50U * 25U);
    HAS_AFTER(cmd("track\r"), "az=70 tilt=110 band=100 zero=70,110 parked=1 stowed=0 dark=20 runs=25 ");
    fake_adc_set_raw(0U, 3000U);
    fake_adc_set_raw(1U, 3000U);
    fake_adc_set_raw(2U, 3000U);
    fake_adc_set_raw(3U, 3000U);
    host_advance_ms(50U);
    HAS_AFTER(cmd("track\r"), "parked=0 ");
}

static void the_button_stows_and_the_lockout_ignores_a_bounce(void)
{
    boot();
    host_advance_ms(100U);
    fake_uart_clear_output();
    host_press_button();
    HAS("EVT stow t_us=103000 lat_us=");
    CHECK_EQ(fake_probe_sets(PLAT_PROBE_EVENT), 1);
    CHECK_EQ(fake_probe_level(PLAT_PROBE_EVENT), 0);
    HAS_AFTER(cmd("track\r"), "stowed=1 ");
    host_advance_ms(100U);
    fake_uart_clear_output();
    host_press_button();
    HAS_NOT("EVT stow");
    CHECK_STR_EQ(cmd("button\r"), "CMD button OK edges=2 accepted=1 ignored=1" EOL);
    host_advance_ms(250U);
    fake_uart_clear_output();
    host_press_button();
    HAS("EVT stow t_us=453000 lat_us=");
    cmd("stats\r");
    HAS("STAT name=stow n=2 ");
    HAS_AFTER(cmd("track\r"), "az=90 tilt=90 ");
}

static void a_failing_servo_is_reported_by_the_stow_event(void)
{
    boot();
    fake_pwm_fail_next(PLAT_ERR_BUS);
    fake_uart_clear_output();
    host_press_button();
    HAS("EVT stow FAIL status=3" EOL);
}

static void the_sensor_fault_is_published_and_recovers(void)
{
    boot();
    CHECK_STR_EQ(cmd("inject sensor 3\r"), "CMD inject OK target=sensor count=3" EOL);
    host_advance_ms(150U);
    HAS("EVT sensor fault" EOL);
    CHECK_EQ(count_of("EVT sensor fault"), 1);
    HAS_AFTER(cmd("track\r"), "runs=0 missed=0 errors=0" EOL);
    CHECK_EQ(fake_probe_level(PLAT_PROBE_T2), 0);
    fake_uart_clear_output();
    host_advance_ms(50U);
    HAS("EVT sensor ok" EOL);
    HAS_AFTER(cmd("track\r"), "runs=1 ");
    host_advance_ms(100U);
    HAS_AFTER(cmd("track\r"), "runs=3 ");
    CHECK_EQ(fake_probe_level(PLAT_PROBE_T2), 0);
}

static void two_failed_reads_are_not_a_fault(void)
{
    boot();
    cmd("inject sensor 2\r");
    host_advance_ms(200U);
    HAS_NOT("EVT sensor");
    HAS_AFTER(cmd("track\r"), "runs=2 ");
}

static void the_bus_fault_back_off_and_recovery(void)
{
    boot();
    CHECK_STR_EQ(cmd("inject bus 3\r"), "CMD inject OK target=bus count=3" EOL);
    CHECK_STR_EQ(cmd("sd read 0\r"), "CMD sd-read FAIL step=read status=3" EOL);
    CHECK_STR_EQ(cmd("sd read 0\r"), "CMD sd-read FAIL step=read status=3" EOL);
    fake_uart_clear_output();
    host_type("sd read 0\r");
    HAS("CMD sd-read FAIL step=read status=3" EOL);
    HAS("EVT bus fault" EOL);
    CHECK_STR_EQ(cmd("sd read 0\r"), "CMD sd-read FAIL step=read status=3" EOL);
    CHECK_STR_EQ(cmd("sd init\r"), "CMD sd-init FAIL status=3" EOL);
    fake_uart_clear_output();
    host_advance_ms(990U);
    HAS_NOT("EVT bus ok");
    host_advance_ms(20U);
    HAS("EVT bus ok" EOL);
    CHECK_STR_EQ(cmd("sd read 0\r"),
                 "CMD sd-read OK block=0 sig=55AA first16=030A11181F262D343B424950575E656C" EOL);
}

static void a_failed_retry_is_tried_again(void)
{
    boot();
    cmd("inject bus 4\r");
    cmd("sd read 0\r");
    cmd("sd read 0\r");
    cmd("sd read 0\r");
    fake_uart_clear_output();
    host_advance_ms(1010U);
    HAS_NOT("EVT bus ok");
    host_advance_ms(1000U);
    HAS("EVT bus ok" EOL);
}

static void a_write_that_fails_three_times_in_a_row_is_a_bus_fault(void)
{
    boot();
    cmd("inject bus 3\r");
    CHECK_STR_EQ(cmd("sd write 9000\r"), "CMD sd-write FAIL step=write status=3" EOL);
    cmd("sd write 9000\r");
    fake_uart_clear_output();
    host_type("sd write 9000\r");
    HAS("EVT bus fault" EOL);
}

static void a_success_resets_the_failure_count(void)
{
    boot();
    cmd("inject bus 2\r");
    cmd("sd read 0\r");
    cmd("sd read 0\r");
    HAS_AFTER(cmd("sd read 0\r"), "CMD sd-read OK");
    fake_uart_clear_output();
    host_type("inject bus 2\r");
    host_type("sd read 0\r");
    host_type("sd read 0\r");
    CHECK_EQ(count_of("CMD sd-read FAIL"), 2);
    HAS_NOT("EVT bus fault");
}

static void inject_usage(void)
{
    boot();
    CHECK_STR_EQ(cmd("inject\r"), "CMD inject FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("inject sensor\r"), "CMD inject FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("inject disk 1\r"), "CMD inject FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("inject bus 70000\r"), "CMD inject FAIL reason=usage" EOL);
}

static void uart_keeps_the_order_and_counts_what_it_drops(void)
{
    boot();
    fake_uart_clear_output();
    CHECK(Uart_say((QActive *)0, "one"));
    CHECK(Uart_say((QActive *)0, "two"));
    CHECK(Uart_say((QActive *)0, "three"));
    CHECK(Uart_say((QActive *)0, "four"));
    CHECK(!Uart_say((QActive *)0, "five"));
    CHECK(!Uart_say((QActive *)0, "six"));
    host_run();
    OUT_IS("one" EOL "two" EOL "three" EOL "four" EOL);
    CHECK_EQ(bsp_count_get(CNT_PRINT_DROPPED), 2);
    CHECK(Uart_say((QActive *)0, "again"));
    host_run();
    HAS("again" EOL);
}

static void a_long_line_is_cut_to_the_text_size(void)
{
    char text[PRINT_TEXT_MAX + 40U];

    boot();
    memset(text, 'x', sizeof text - 1U);
    text[sizeof text - 1U] = '\0';
    fake_uart_clear_output();
    CHECK(Uart_say((QActive *)0, "%s", text));
    host_run();
    CHECK_EQ(strlen(fake_uart_output()), PRINT_TEXT_MAX - 1U);
    CHECK_STR_EQ(fake_uart_output() + PRINT_TEXT_MAX - 3U, EOL);
}

static void the_pools_are_never_close_to_empty_in_normal_use(void)
{
    boot();
    cmd("stats\r");
    cmd("tasks\r");
    cmd("sd read 0\r");
    host_advance_ms(500U);
    printf("    pool minimum free: P0=%u P1=%u P2=%u\n", host_pool_min(0U), host_pool_min(1U),
           host_pool_min(2U));
    CHECK(host_pool_min(0U) >= 6U);
    CHECK(host_pool_min(1U) >= 3U);
    CHECK(host_pool_min(2U) >= 1U);
    CHECK_EQ(bsp_count_get(CNT_PRINT_DROPPED), 0);
}

#define LOG_STATUS_0 "CMD log OK on=0 seq=0 stored=0 blocks=0 dropped=0 errors=0 flushes=0 " \
                     "flush_max_us=0" EOL

static void post_note(uint32_t t_ms)
{
    LogNoteEvt *n = Q_NEW(LogNoteEvt, LOG_NOTE_SIG);

    n->t_ms = t_ms;
    n->raw[0] = 1U;
    n->raw[1] = 2U;
    n->raw[2] = 3U;
    n->raw[3] = 4U;
    n->az = 45U;
    n->tilt = 90U;
    n->flags = 0U;
    QACTIVE_POST(AO_Logger, &n->super, (void *)0);
}

static void post_log_req(uint8_t id, uint32_t n)
{
    LogReqEvt *r = Q_NEW(LogReqEvt, LOG_REQ_SIG);

    r->done_to = AO_Console;
    r->id = id;
    r->n = n;
    QACTIVE_POST(AO_Logger, &r->super, (void *)0);
}

static void log_status_and_switch(void)
{
    boot();
    CHECK_STR_EQ(cmd("log\r"), LOG_STATUS_0);
    CHECK_STR_EQ(cmd("log on\r"), "CMD log OK on=1" EOL);
    HAS_AFTER(cmd("log\r"), "CMD log OK on=1 seq=0 ");
    CHECK_STR_EQ(cmd("log off\r"), "CMD log OK on=0" EOL);
    CHECK_STR_EQ(cmd("log frob\r"), "CMD log FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("log on off\r"), "CMD log FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("log get\r"), "CMD log FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("log get x\r"), "CMD log-get FAIL reason=usage" EOL);
}

static void notes_are_taken_only_while_the_log_is_on(void)
{
    boot();
    host_advance_ms(200U);
    HAS_AFTER(cmd("log\r"), "CMD log OK on=0 seq=0 stored=0 ");
    cmd("log on\r");
    host_advance_ms(500U);
    HAS_AFTER(cmd("log\r"), "CMD log OK on=1 seq=10 stored=0 blocks=0 dropped=0 errors=0 ");
    cmd("log off\r");
    host_advance_ms(200U);
    HAS_AFTER(cmd("log\r"), "CMD log OK on=0 seq=10 ");
}

static void flush_writes_the_block_and_get_reads_a_record_back(void)
{
    boot();
    cmd("log on\r");
    host_advance_ms(250U);
    HAS_AFTER(cmd("log flush\r"), "CMD log-flush OK stored=5 blocks=0 us=");
    CHECK_EQ(fake_sd_write_count(), 1);
    CHECK_EQ(fake_sd_stored_index(), 8192);
    CHECK_STR_EQ(cmd("log flush\r"), "CMD log-flush OK stored=5 blocks=0 us=0" EOL);
    CHECK_EQ(fake_sd_write_count(), 1);
    HAS_AFTER(cmd("log get 0\r"), "CMD log-get OK n=0 t_ms=50 raw=1025,2050,3074,4095 az=");
    HAS_AFTER(cmd("log get 4\r"), "CMD log-get OK n=4 t_ms=250 ");
    HAS_AFTER(cmd("log get 4\r"), " ok=1" EOL);
    CHECK_STR_EQ(cmd("log get 5\r"), "CMD log-get FAIL reason=range stored=5" EOL);
    cmd("stats\r");
    HAS("STAT name=logflush n=1 ");
}

static void a_full_block_moves_on_and_the_status_counts_it(void)
{
    boot();
    cmd("log on\r");
    host_advance_ms(800U);
    HAS_AFTER(cmd("log flush\r"), "CMD log-flush OK stored=16 blocks=1 us=");
    host_advance_ms(100U);
    HAS_AFTER(cmd("log\r"), "CMD log OK on=1 seq=18 stored=16 blocks=1 dropped=0 errors=0 flushes=1 ");
    HAS_AFTER(cmd("log get 15\r"), "CMD log-get OK n=15 t_ms=800 ");
    CHECK_EQ(fake_sd_stored_index(), 8192);
}

static void the_log_flushes_by_itself_when_a_block_is_due(void)
{
    boot();
    cmd("log on\r");
    host_advance_ms(900U);
    host_advance_ms(200U);
    CHECK_EQ(fake_sd_write_count(), 1);
    HAS_AFTER(cmd("log\r"), "blocks=1 ");
}

static void a_full_block_is_written_with_its_last_note_not_at_the_next_poll(void)
{
    uint32_t i;

    boot();
    cmd("log on\r");
    for (i = 1U; i <= 15U; i++) {
        post_note(i);
        host_run();
    }
    CHECK_EQ(fake_sd_write_count(), 0);
    post_note(16U);
    host_run();
    CHECK_EQ(fake_sd_write_count(), 1);
    HAS_AFTER(cmd("log\r"), "CMD log OK on=1 seq=16 stored=16 blocks=1 dropped=0 ");
}

static void notes_that_arrive_during_a_flush_wait_for_it(void)
{
    boot();
    cmd("log on\r");
    fake_uart_clear_output();
    post_note(1U);
    post_note(2U);
    host_run();
    post_log_req(LOG_FLUSH, 0U);
    post_note(3U);
    post_note(4U);
    host_run();
    HAS("CMD log-flush OK stored=2 blocks=0 us=");
    HAS_AFTER(cmd("log\r"), "CMD log OK on=1 seq=4 stored=2 blocks=0 dropped=0 ");
    HAS_AFTER(cmd("log flush\r"), "CMD log-flush OK stored=4 ");
    CHECK_EQ(fake_sd_write_count(), 2);
}

static void a_second_request_during_a_flush_is_deferred_not_refused(void)
{
    boot();
    cmd("log on\r");
    post_note(1U);
    host_run();
    fake_uart_clear_output();
    post_log_req(LOG_FLUSH, 0U);
    post_log_req(LOG_GET, 0U);
    host_run();
    HAS("CMD log-flush OK stored=1 ");
    HAS("CMD log-get OK n=0 ");
    HAS_NOT("FAIL");
}

static void a_failed_flush_is_reported_and_retried_after_the_back_off(void)
{
    boot();
    cmd("log on\r");
    host_advance_ms(100U);
    cmd("inject bus 1\r");
    CHECK_STR_EQ(cmd("log flush\r"), "CMD log-flush FAIL status=3" EOL);
    HAS_AFTER(cmd("log\r"), "errors=1 ");
    CHECK_EQ(fake_sd_write_count(), 0);
    HAS_AFTER(cmd("log flush\r"), "CMD log-flush OK stored=2 ");
}

static void the_bus_fault_keeps_the_logger_from_trying_the_card(void)
{
    boot();
    cmd("log on\r");
    host_advance_ms(700U);
    cmd("inject bus 3\r");
    cmd("sd read 0\r");
    cmd("sd read 0\r");
    fake_uart_clear_output();
    host_type("sd read 0\r");
    HAS("EVT bus fault" EOL);
    host_advance_ms(200U);
    HAS_AFTER(cmd("log\r"), "seq=16 stored=0 blocks=0 dropped=2 errors=0 ");
    CHECK_EQ(fake_sd_write_count(), 0);
    fake_uart_clear_output();
    host_advance_ms(1000U);
    HAS("EVT bus ok" EOL);
    host_advance_ms(200U);
    CHECK_EQ(fake_sd_write_count(), 1);
    HAS_AFTER(cmd("log\r"), "blocks=1 ");
}

static void the_automatic_flush_follows_the_switch(void)
{
    boot();
    cmd("log on\r");
    host_advance_ms(400U);
    cmd("log off\r");
    host_advance_ms(11000U);
    CHECK_EQ(fake_sd_write_count(), 0);
    cmd("log on\r");
    host_advance_ms(200U);
    CHECK_EQ(fake_sd_write_count(), 1);
    HAS_AFTER(cmd("log\r"), "stored=8 ");
}

static void a_flush_during_a_bus_fault_fails_at_once_and_works_after_it(void)
{
    boot();
    host_press_button();
    cmd("log on\r");
    host_advance_ms(300U);
    host_press_button();
    HAS_AFTER(cmd("log\r"), "seq=1 stored=0 blocks=0 dropped=0 errors=0 ");
    cmd("inject bus 1\r");
    CHECK_STR_EQ(cmd("log flush\r"), "CMD log-flush FAIL status=3" EOL);
    HAS_AFTER(cmd("log flush\r"), "CMD log-flush OK stored=1 blocks=0 us=");
    host_advance_ms(300U);
    host_press_button();
    cmd("inject bus 3\r");
    cmd("sd read 0\r");
    cmd("sd read 0\r");
    fake_uart_clear_output();
    host_type("sd read 0\r");
    HAS("EVT bus fault" EOL);
    CHECK_STR_EQ(cmd("log flush\r"), "CMD log-flush FAIL status=3" EOL);
    fake_uart_clear_output();
    host_advance_ms(1100U);
    HAS("EVT bus ok" EOL);
    HAS_AFTER(cmd("log flush\r"), "CMD log-flush OK stored=2 blocks=0 us=");
    HAS_AFTER(cmd("log\r"), "CMD log OK on=1 seq=2 stored=2 blocks=0 dropped=0 errors=2 flushes=2 ");
}

static void load_reports_its_status(void)
{
    boot();
    CHECK_STR_EQ(cmd("load\r"), "CMD load OK us=0 active=0" EOL);
    CHECK_STR_EQ(cmd("load 100\r"), "CMD load FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("load x 5\r"), "CMD load FAIL reason=usage" EOL);
    CHECK_STR_EQ(cmd("load 100 0\r"), "CMD load FAIL reason=range" EOL);
    CHECK_STR_EQ(cmd("load 100000 100\r"), "CMD load FAIL reason=range" EOL);
}

static void a_load_run_burns_rests_and_reports_the_end_on_its_own(void)
{
    boot();
    host_advance_ms(100U);
    CHECK_STR_EQ(cmd("load 200 60\r"), "CMD load OK us=200 ms=60" EOL);
    CHECK_STR_EQ(cmd("load\r"), "CMD load OK us=200 active=1" EOL);
    fake_uart_clear_output();
    host_advance_ms(70U);
    HAS("EVT load done us=200 ms=");
    HAS("STAT load window_ms=");
    CHECK_STR_EQ(cmd("load\r"), "CMD load OK us=200 active=0" EOL);
    CHECK(host_now_cycles() > 0U);
}

static void a_new_load_replaces_the_running_one_and_time_has_to_wait(void)
{
    boot();
    cmd("load 100 500\r");
    HAS_AFTER(cmd("time\r"), "CMD time FAIL reason=busy" EOL);
    HAS_AFTER(cmd("load 300 40\r"), "CMD load OK us=300 ms=40" EOL);
    CHECK_STR_EQ(cmd("load\r"), "CMD load OK us=300 active=1" EOL);
    fake_uart_clear_output();
    host_advance_ms(60U);
    HAS("EVT load done us=300 ms=");
    CHECK_EQ(count_of("EVT load done"), 1);
}

static void a_load_run_restarts_the_window_and_the_tracker_period(void)
{
    boot();
    host_advance_ms(500U);
    cmd("stats\r");
    HAS("STAT name=track n=10 ");
    cmd("load 100 500\r");
    host_advance_ms(10U);
    cmd("stats\r");
    HAS("STAT name=track n=0 ");
    host_advance_ms(100U);
    cmd("stats\r");
    HAS("STAT name=track n=2 ");
    HAS("STAT name=period n=1 ");
}

static void the_end_of_a_run_waits_for_the_command_in_progress(void)
{
    static const QEvt rx = QEVT_INITIALIZER(RX_NOTIFY_SIG);
    LoadDoneEvt *d;
    const char *out;
    const char *adc_at;
    const char *done_at;

    boot();
    fake_uart_clear_output();
    fake_uart_feed("adc\r");
    QACTIVE_POST(AO_Console, &rx, (void *)0);
    d = Q_NEW(LoadDoneEvt, LOAD_DONE_SIG);
    d->us = 100U;
    d->ms = 30U;
    QACTIVE_POST(AO_Console, &d->super, (void *)0);
    host_run();
    HAS("CMD adc OK raw=1025,2050,3074,4095" EOL);
    HAS("EVT load done us=100 ms=30" EOL);
    out = fake_uart_output();
    adc_at = strstr(out, "CMD adc OK");
    done_at = strstr(out, "EVT load done");
    CHECK(adc_at != (const char *)0 && done_at != (const char *)0 && adc_at < done_at);
    CHECK_EQ(bsp_count_get(CNT_PRINT_DROPPED), 0);
    CHECK_EQ(count_of("EVT load done"), 1);
}

static void time_measures_the_clock_reads_in_slices(void)
{
    boot();
    CHECK_STR_EQ(cmd("time\r"), "CMD time OK hz=12000000 read_cycles=1 backsteps=0" EOL);
    CHECK_STR_EQ(cmd("time\r"), "CMD time OK hz=12000000 read_cycles=1 backsteps=0" EOL);
    HAS_AFTER(cmd("load\r"), "active=0");
}

static void time_leaves_the_tracker_alone(void)
{
    boot();
    host_advance_ms(100U);
    fake_uart_clear_output();
    host_type("time\r");
    host_advance_ms(100U);
    HAS("CMD time OK hz=12000000 read_cycles=1 backsteps=0" EOL);
    HAS_AFTER(cmd("track\r"), "runs=4 ");
}

#define RUN_ISOLATED(fn) \
    do { \
        pid_t pid_; \
        int st_ = 0; \
        printf("  %s\n", #fn); \
        fflush(stdout); \
        pid_ = fork(); \
        if (pid_ == 0) { \
            fn(); \
            fflush(stdout); \
            _exit((mt_failures != 0) ? 1 : 0); \
        } \
        (void)waitpid(pid_, &st_, 0); \
        scenarios++; \
        if (!WIFEXITED(st_) || WEXITSTATUS(st_) != 0) { \
            failed++; \
            printf("    ^ scenario failed\n"); \
        } \
    } while (0)

int main(void)
{
    int scenarios = 0;
    int failed = 0;

    RUN_ISOLATED(boot_selftest_golden_output);
    RUN_ISOLATED(boot_selftest_adc_failure_does_not_stop_the_others);
    RUN_ISOLATED(boot_selftest_spi_failure_takes_the_card_with_it);
    RUN_ISOLATED(boot_selftest_sd_without_signature);
    RUN_ISOLATED(selftest_command_prints_the_cmd_line_last);
    RUN_ISOLATED(commands_have_the_lr4_replies);
    RUN_ISOLATED(button_init_failure_is_reported);
    RUN_ISOLATED(sd_commands);
    RUN_ISOLATED(sd_write_in_slices_while_the_card_is_busy);
    RUN_ISOLATED(a_card_that_is_not_there);
    RUN_ISOLATED(receive_line_handling);
    RUN_ISOLATED(a_burst_longer_than_one_drain_is_all_processed);
    RUN_ISOLATED(stats_report);
    RUN_ISOLATED(tasks_report);
    RUN_ISOLATED(qstat_report);
    RUN_ISOLATED(qstat_follows_the_load);
    RUN_ISOLATED(the_tracker_follows_the_light_every_50_ms);
    RUN_ISOLATED(the_dark_parks_the_heliostat_after_20_samples);
    RUN_ISOLATED(the_button_stows_and_the_lockout_ignores_a_bounce);
    RUN_ISOLATED(a_failing_servo_is_reported_by_the_stow_event);
    RUN_ISOLATED(the_sensor_fault_is_published_and_recovers);
    RUN_ISOLATED(two_failed_reads_are_not_a_fault);
    RUN_ISOLATED(the_bus_fault_back_off_and_recovery);
    RUN_ISOLATED(a_failed_retry_is_tried_again);
    RUN_ISOLATED(a_write_that_fails_three_times_in_a_row_is_a_bus_fault);
    RUN_ISOLATED(a_success_resets_the_failure_count);
    RUN_ISOLATED(inject_usage);
    RUN_ISOLATED(uart_keeps_the_order_and_counts_what_it_drops);
    RUN_ISOLATED(a_long_line_is_cut_to_the_text_size);
    RUN_ISOLATED(log_status_and_switch);
    RUN_ISOLATED(notes_are_taken_only_while_the_log_is_on);
    RUN_ISOLATED(flush_writes_the_block_and_get_reads_a_record_back);
    RUN_ISOLATED(a_full_block_moves_on_and_the_status_counts_it);
    RUN_ISOLATED(the_log_flushes_by_itself_when_a_block_is_due);
    RUN_ISOLATED(a_full_block_is_written_with_its_last_note_not_at_the_next_poll);
    RUN_ISOLATED(notes_that_arrive_during_a_flush_wait_for_it);
    RUN_ISOLATED(a_second_request_during_a_flush_is_deferred_not_refused);
    RUN_ISOLATED(a_failed_flush_is_reported_and_retried_after_the_back_off);
    RUN_ISOLATED(the_bus_fault_keeps_the_logger_from_trying_the_card);
    RUN_ISOLATED(the_automatic_flush_follows_the_switch);
    RUN_ISOLATED(a_flush_during_a_bus_fault_fails_at_once_and_works_after_it);
    RUN_ISOLATED(load_reports_its_status);
    RUN_ISOLATED(a_load_run_burns_rests_and_reports_the_end_on_its_own);
    RUN_ISOLATED(a_new_load_replaces_the_running_one_and_time_has_to_wait);
    RUN_ISOLATED(a_load_run_restarts_the_window_and_the_tracker_period);
    RUN_ISOLATED(the_end_of_a_run_waits_for_the_command_in_progress);
    RUN_ISOLATED(time_measures_the_clock_reads_in_slices);
    RUN_ISOLATED(time_leaves_the_tracker_alone);
    RUN_ISOLATED(the_pools_are_never_close_to_empty_in_normal_use);
    printf("%s: %d scenarios, %d failed\n", __FILE__, scenarios, failed);
    return (failed != 0) ? 1 : 0;
}
