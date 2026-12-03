#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "minitest.h"

void *tl_memcpy(void *d, const void *s, size_t n);
void *tl_memset(void *d, int c, size_t n);
size_t tl_strlen(const char *s);
int tl_strcmp(const char *a, const char *b);
char *tl_strcpy(char *d, const char *s);
char *tl_strncpy(char *d, const char *s, size_t n);

#define PAD 8U
#define MAXN 70U

static int sign(int x)
{
    return (x > 0) - (x < 0);
}

static void test_memcpy_copies_every_length_and_alignment_and_nothing_else(void)
{
    uint8_t src[MAXN + 16U];
    uint8_t want[MAXN + 2U * PAD + 8U];
    uint8_t got[MAXN + 2U * PAD + 8U];
    size_t n;
    size_t so;
    size_t dof;
    size_t i;

    for (i = 0U; i < sizeof src; i++) {
        src[i] = (uint8_t)(i * 7U + 3U);
    }
    for (n = 0U; n <= MAXN; n++) {
        for (so = 0U; so < 4U; so++) {
            for (dof = 0U; dof < 4U; dof++) {
                memset(want, 0xEE, sizeof want);
                memset(got, 0xEE, sizeof got);
                (void)memcpy(want + PAD + dof, src + so, n);
                CHECK(tl_memcpy(got + PAD + dof, src + so, n) == got + PAD + dof);
                CHECK_EQ(memcmp(want, got, sizeof want), 0);
            }
        }
    }
}

static void test_memset_fills_every_length_and_alignment_and_nothing_else(void)
{
    static const int values[] = { 0, 0xFF, 0x5A, 0x1A5, -1 };
    uint8_t want[MAXN + 2U * PAD + 8U];
    uint8_t got[MAXN + 2U * PAD + 8U];
    size_t n;
    size_t dof;
    unsigned v;

    for (v = 0U; v < sizeof values / sizeof values[0]; v++) {
        for (n = 0U; n <= MAXN; n++) {
            for (dof = 0U; dof < 4U; dof++) {
                memset(want, 0xEE, sizeof want);
                memset(got, 0xEE, sizeof got);
                (void)memset(want + PAD + dof, values[v], n);
                CHECK(tl_memset(got + PAD + dof, values[v], n) == got + PAD + dof);
                CHECK_EQ(memcmp(want, got, sizeof want), 0);
            }
        }
    }
}

static void test_strlen_counts_up_to_the_terminator(void)
{
    char buf[40];
    size_t n;

    for (n = 0U; n < 33U; n++) {
        memset(buf, 'x', sizeof buf);
        buf[n] = '\0';
        CHECK_EQ(tl_strlen(buf), n);
    }
    CHECK_EQ(tl_strlen(""), 0U);
}

static void test_strcmp_orders_like_the_library_and_treats_bytes_as_unsigned(void)
{
    static const char *const words[] = { "", "a", "ab", "abc", "abd", "b", "stats", "stat",
                                         "stats-reset", "\xC3\xA9", "A", "\x7F", "\x80" };
    unsigned i;
    unsigned j;

    for (i = 0U; i < sizeof words / sizeof words[0]; i++) {
        for (j = 0U; j < sizeof words / sizeof words[0]; j++) {
            CHECK_EQ(sign(tl_strcmp(words[i], words[j])), sign(strcmp(words[i], words[j])));
        }
    }
}

static void test_strcpy_copies_the_terminator_too(void)
{
    char got[24];

    memset(got, 'z', sizeof got);
    CHECK(tl_strcpy(got, "hello") == got);
    CHECK_EQ(memcmp(got, "hello\0zzz", 9U), 0);
    (void)tl_strcpy(got, "");
    CHECK_EQ(got[0], '\0');
    CHECK_EQ(got[1], 'e');
}

static void test_strncpy_pads_with_zeros_and_does_not_terminate_a_long_source(void)
{
    char want[24];
    char got[24];
    size_t n;
    unsigned w;
    static const char *const srcs[] = { "", "a", "abcd", "abcdefgh", "abcdefghijklmnop" };

    for (w = 0U; w < sizeof srcs / sizeof srcs[0]; w++) {
        for (n = 0U; n <= 20U; n++) {
            memset(want, 'z', sizeof want);
            memset(got, 'z', sizeof got);
            (void)strncpy(want, srcs[w], n);
            CHECK(tl_strncpy(got, srcs[w], n) == got);
            CHECK_EQ(memcmp(want, got, sizeof want), 0);
        }
    }
}

int main(void)
{
    RUN(test_memcpy_copies_every_length_and_alignment_and_nothing_else);
    RUN(test_memset_fills_every_length_and_alignment_and_nothing_else);
    RUN(test_strlen_counts_up_to_the_terminator);
    RUN(test_strcmp_orders_like_the_library_and_treats_bytes_as_unsigned);
    RUN(test_strcpy_copies_the_terminator_too);
    RUN(test_strncpy_pads_with_zeros_and_does_not_terminate_a_long_source);
    return REPORT();
}
