#include <stddef.h>
#include <stdint.h>

#ifndef TL_NAME
#define TL_NAME(n) n
#endif

typedef uint32_t __attribute__((may_alias)) tl_word_t;

void *TL_NAME(memcpy)(void *d, const void *s, size_t n)
{
    uint8_t *dp = (uint8_t *)d;
    const uint8_t *sp = (const uint8_t *)s;

    if ((((uintptr_t)dp | (uintptr_t)sp) & 3U) == 0U) {
        tl_word_t *dw = (tl_word_t *)dp;
        const tl_word_t *sw = (const tl_word_t *)sp;

        for (; n >= 4U; n -= 4U) {
            *dw++ = *sw++;
        }
        dp = (uint8_t *)dw;
        sp = (const uint8_t *)sw;
    }
    while (n-- != 0U) {
        *dp++ = *sp++;
    }
    return d;
}

void *TL_NAME(memset)(void *d, int c, size_t n)
{
    uint8_t *dp = (uint8_t *)d;

    if (((uintptr_t)dp & 3U) == 0U) {
        const uint32_t w = (uint32_t)(uint8_t)c * 0x01010101U;
        tl_word_t *dw = (tl_word_t *)dp;

        for (; n >= 4U; n -= 4U) {
            *dw++ = w;
        }
        dp = (uint8_t *)dw;
    }
    while (n-- != 0U) {
        *dp++ = (uint8_t)c;
    }
    return d;
}

size_t TL_NAME(strlen)(const char *s)
{
    const char *p = s;

    while (*p != '\0') {
        p++;
    }
    return (size_t)(p - s);
}

int TL_NAME(strcmp)(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

char *TL_NAME(strcpy)(char *d, const char *s)
{
    char *p = d;

    while ((*p++ = *s++) != '\0') {
    }
    return d;
}

char *TL_NAME(strncpy)(char *d, const char *s, size_t n)
{
    char *p = d;

    for (; n != 0U && *s != '\0'; n--) {
        *p++ = *s++;
    }
    while (n-- != 0U) {
        *p++ = '\0';
    }
    return d;
}

#ifndef TL_NO_ERRNO
static int tl_errno;

int *__errno(void)
{
    return &tl_errno;
}

void __libc_init_array(void)
{
}
#endif
