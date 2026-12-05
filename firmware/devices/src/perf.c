#include <string.h>
#include "fmt.h"
#include "perf.h"

void perf_stat_init(perf_stat_t *s, const char *name)
{
    if (s == NULL) {
        return;
    }
    memset(s, 0, sizeof *s);
    s->name = name;
}

void perf_stat_add(perf_stat_t *s, uint32_t cycles)
{
    if (s == NULL) {
        return;
    }
    if (s->count == 0U || cycles < s->min) {
        s->min = cycles;
    }
    if (cycles > s->max) {
        s->max = cycles;
    }
    s->sum += cycles;
    s->count++;
}

#ifdef PERF_NO_INT64

static uint64_t mul32(uint32_t a, uint32_t b)
{
    uint32_t a0 = a & 0xFFFFU;
    uint32_t a1 = a >> 16;
    uint32_t b0 = b & 0xFFFFU;
    uint32_t b1 = b >> 16;
    uint32_t p00 = a0 * b0;
    uint32_t p01 = a0 * b1;
    uint32_t p10 = a1 * b0;
    uint32_t p11 = a1 * b1;
    uint32_t mid = (p00 >> 16) + (p01 & 0xFFFFU) + (p10 & 0xFFFFU);
    uint32_t lo = (p00 & 0xFFFFU) | (mid << 16);
    uint32_t hi = p11 + (p01 >> 16) + (p10 >> 16) + (mid >> 16);

    return ((uint64_t)hi << 32) | lo;
}

static uint64_t div64(uint64_t n, uint32_t d)
{
    uint32_t nl = (uint32_t)n;
    uint32_t qh = (uint32_t)(n >> 32) / d;
    uint32_t r = (uint32_t)(n >> 32) % d;
    uint32_t ql = 0U;
    unsigned i;

    for (i = 0U; i < 32U; i++) {
        uint32_t carry = r >> 31;

        r = (r << 1) | (nl >> 31);
        nl <<= 1;
        ql <<= 1;
        if (carry != 0U || r >= d) {
            r -= d;
            ql |= 1U;
        }
    }
    return ((uint64_t)qh << 32) | ql;
}

uint32_t perf_muldiv(uint32_t a, uint32_t b, uint32_t d)
{
    if (d == 0U) {
        return 0U;
    }
    return (uint32_t)div64(mul32(a, b), d);
}

uint32_t perf_cycles_to_us(uint32_t cycles, uint32_t hz)
{
    uint32_t per_us;

    if (hz == 0U) {
        return 0U;
    }
    if (hz % 1000000U == 0U) {
        per_us = hz / 1000000U;
        return cycles / per_us + (cycles % per_us + per_us / 2U) / per_us;
    }
    return (uint32_t)div64(mul32(cycles, 1000000U) + hz / 2U, hz);
}

#else

uint32_t perf_muldiv(uint32_t a, uint32_t b, uint32_t d)
{
    if (d == 0U) {
        return 0U;
    }
    return (uint32_t)(((uint64_t)a * b) / d);
}

uint32_t perf_cycles_to_us(uint32_t cycles, uint32_t hz)
{
    if (hz == 0U) {
        return 0U;
    }
    return (uint32_t)(((uint64_t)cycles * 1000000U + hz / 2U) / hz);
}

#endif /* PERF_NO_INT64 */

void perf_clock_init(perf_clock_t *c, uint32_t now)
{
    if (c == NULL) {
        return;
    }
    c->last = now;
    c->rem = 0U;
    c->ms = 0U;
}

uint32_t perf_clock_advance(perf_clock_t *c, uint32_t now, uint32_t hz)
{
    uint32_t per_ms = hz / 1000U;
    uint32_t delta;

    if (c == NULL) {
        return 0U;
    }
    delta = now - c->last;
    c->last = now;
    if (per_ms == 0U) {
        return c->ms;
    }
    c->ms += delta / per_ms;
    c->rem += delta % per_ms;
    if (c->rem >= per_ms) {
        c->ms++;
        c->rem -= per_ms;
    }
    return c->ms;
}

int perf_stat_format(const perf_stat_t *s, uint32_t hz, char *buf, size_t size)
{
    uint32_t avg = 0U;

    if (s == NULL || buf == NULL || size == 0U) {
        return -1;
    }
    if (s->count != 0U) {
#ifdef PERF_NO_INT64
        avg = ((s->sum >> 32) == 0U) ? (uint32_t)s->sum / s->count
                                     : (uint32_t)div64(s->sum, s->count);
#else
        avg = (uint32_t)(s->sum / s->count);
#endif
    }
    return fmt_snprintf(buf, size, "STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu",
                    (s->name != NULL) ? s->name : "?", (unsigned long)s->count,
                    (unsigned long)perf_cycles_to_us(s->min, hz),
                    (unsigned long)perf_cycles_to_us(avg, hz),
                    (unsigned long)perf_cycles_to_us(s->max, hz));
}
