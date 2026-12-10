/**
 * @file console.c
 * @brief Console backends and a minimal printf.
 */
#include "console.h"

#include <stdarg.h>
#include <stdint.h>

#include "regs.h"

#ifdef IB_CONSOLE_SEMIHOST
static int semihost(int op, void *arg)
{
    register int r0 __asm__("r0") = op;
    register void *r1 __asm__("r1") = arg;
    __asm__ volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}
void con_init(void) {}
static void put_char(char c)
{
    semihost(0x03, &c); /* SYS_WRITEC */
}
void con_exit(int failed)
{
    /* ADP_Stopped_ApplicationExit (0x20026) -> QEMU exit 0, anything else -> 1. */
    semihost(0x18, (void *)(uintptr_t)(failed ? 0x20023u : 0x20026u));
    for (;;) {
    }
}
#else
void con_init(void)
{
    RCC_AHB1ENR |= 1u << 0;  /* GPIOA */
    RCC_APB1ENR |= 1u << 17; /* USART2 */
    GPIOA_MODER = (GPIOA_MODER & ~(3u << 4)) | (2u << 4);  /* PA2 alternate function */
    GPIOA_AFRL = (GPIOA_AFRL & ~(0xFu << 8)) | (7u << 8);  /* AF7 = USART2_TX */
    USART2_BRR = 0x8Bu;                                    /* 16 MHz HSI / 115200 */
    USART2_CR1 = (1u << 13) | (1u << 3);                   /* UE | TE */
}
static void put_char(char c)
{
    while (!(USART2_SR & (1u << 7))) { /* TXE */
    }
    USART2_DR = (uint32_t)(uint8_t)c;
}
void con_exit(int failed)
{
    (void)failed;
    for (;;) {
    }
}
#endif

void con_puts(const char *s)
{
    while (*s) {
        if (*s == '\n') put_char('\r');
        put_char(*s++);
    }
}

static void put_uint(uint32_t v, unsigned base, int width)
{
    char buf[12];
    int n = 0;
    do {
        const unsigned d = v % base;
        buf[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v /= base;
    } while (v && n < (int)sizeof(buf));
    while (n < width) buf[n++] = '0';
    while (n) put_char(buf[--n]);
}

void con_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p; ++p) {
        if (*p != '%') {
            if (*p == '\n') put_char('\r');
            put_char(*p);
            continue;
        }
        ++p;
        int width = 0;
        if (*p == '0') {
            ++p;
            width = *p++ - '0';
        }
        switch (*p) {
        case 's': con_puts(va_arg(ap, const char *)); break;
        case 'u': put_uint(va_arg(ap, uint32_t), 10, width); break;
        case 'x': put_uint(va_arg(ap, uint32_t), 16, width); break;
        case 'd': {
            const int v = va_arg(ap, int);
            if (v < 0) { put_char('-'); put_uint((uint32_t)(-v), 10, width); }
            else put_uint((uint32_t)v, 10, width);
            break;
        }
        case '%': put_char('%'); break;
        default: put_char('?'); break;
        }
    }
    va_end(ap);
}
