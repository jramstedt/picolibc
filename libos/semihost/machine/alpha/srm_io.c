#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <machine/hwrpb.h>

int get_cmdline(char *buffer, int size);

/* SRM Console Callback Command Codes (Alpha Architecture Manual) */
#define SRM_CMD_GETC                0x01
#define SRM_CMD_PUTS                0x02
#define SRM_CMD_GET_ENV             0x22

/* GETC R0<63:62> Return Status Codes */
#define SRM_GETC_STATUS_SHIFT       62
#define SRM_GETC_SUCCESS            0x0ULL  /* 00: Success, char in R0<31:0> */
#define SRM_GETC_NOT_READY          0x2ULL  /* 10: Character not yet ready */
#define SRM_GETC_ERROR              0x3ULL  /* 11: Character received with error */

/* PUTS R0<63:61> Return Status Codes */
#define SRM_PUTS_STATUS_SHIFT       61
#define SRM_PUTS_SUCCESS            0x0ULL  /* 000: Success, some bytes written */
#define SRM_PUTS_PARTIAL_ERR        0x2ULL  /* 010: Some bytes written, terminal error */
#define SRM_PUTS_NOT_READY          0x4ULL  /* 100: TXBUF full, no bytes written */
#define SRM_PUTS_PREV_ERR           0x5ULL  /* 101: Previous write failed */
#define SRM_PUTS_ERROR              0x6ULL  /* 110: Terminal error (bad R19 length) */

/* ENV */
#define SRM_ENV_BOOT_OSFLAGS        0x07
#define SRM_ENV_BOOTED_OSFLAGS      0x08

/* srm_dispatch.S */
extern uint64_t srm_callback_dispatch(
        uint64_t code,
        uint64_t unit,
        uintptr_t buffer,
        size_t length
);

/* Write a contiguous buffer via SRM PUTS, retrying if TXBUF is full or partially written */
static int srm_write_buf(const char *buf, size_t len)
{
    size_t offset = 0;

    while (offset < len) {
        uint64_t res = srm_callback_dispatch(
                SRM_CMD_PUTS,
                0,
                (uintptr_t)(buf + offset),
                len - offset
        );
        uint64_t status = res >> SRM_PUTS_STATUS_SHIFT;
        uint32_t written = (uint32_t)(res & 0xFFFFFFFFULL);

        if (status == SRM_PUTS_SUCCESS) {
            offset += written;
        } else if (status == SRM_PUTS_NOT_READY) {
            /* TXBUF full (status 100): retry remaining bytes */
            continue;
        } else {
            /* Error (010, 101, 110) */
            return -1;
        }
    }

    return 0;
}

static int srm_putc(char c, FILE *file)
{
    (void)file;
    if (!hwrpb_ptr)
        return EOF;

    if (c == '\n') {
        static const char crlf[2] = { '\r', '\n' };
        if (srm_write_buf(crlf, 2) < 0)
            return EOF;
    } else {
        if (srm_write_buf(&c, 1) < 0)
            return EOF;
    }

    return (unsigned char)c;
}

static int srm_getc(FILE *file)
{
    (void)file;
    if (!hwrpb_ptr)
        return EOF;

    uint64_t res, status;

    /* Poll GETC until R0<63:62> == '00' */
    do {
        res = srm_callback_dispatch(SRM_CMD_GETC, 0, 0, 0);
        status = res >> SRM_GETC_STATUS_SHIFT;
        if (status == SRM_GETC_ERROR)
            return EOF;
    } while (status != SRM_GETC_SUCCESS);

    /* Extract character from R0<31:0> */
    char ch = (char)(res & 0xFF);

    /* Convert serial CR (\r) to LF (\n) */
    if (ch == '\r')
        ch = '\n';

    return (unsigned char)ch;
}

static int srm_read_env_var(uint64_t env_id, char *buf, size_t len)
{
    uint64_t res = srm_callback_dispatch(
        SRM_CMD_GET_ENV,
        env_id,
        (uintptr_t)buf,
        len - 1
    );

    /* R0<63:61>: 000 = success, 001 = truncated; >= 010 = failure */
    if ((res >> 61) > 1) {
        return -1;
    }

    size_t copied = (size_t)(res & 0xFFFFFFFFULL);
    if (copied >= len) {
        copied = len - 1;
    }
    buf[copied] = '\0';
    return (int)copied;
}

int get_cmdline(char *buffer, int size)
{
    if (!hwrpb_ptr || !buffer || size <= 1) {
        return -1;
    }

    /* Guarantee 8-byte alignment for SRM GET_ENV R18 requirement */
    static char aligned_buf[1024] __attribute__((aligned(8)));
    size_t max_len = (size_t)size < sizeof(aligned_buf) ? (size_t)size : sizeof(aligned_buf);

    int n = srm_read_env_var(SRM_ENV_BOOTED_OSFLAGS, aligned_buf, max_len);
    if (n <= 0) {
        n = srm_read_env_var(SRM_ENV_BOOT_OSFLAGS, aligned_buf, max_len);
    }
    if (n <= 0) {
        return -1;
    }

    __builtin_memcpy(buffer, aligned_buf, (size_t)n + 1);
    return 0;
}

void _exit(int status)
{
    char buf[24];
    int i = 0;

    buf[i++] = '\n';
    buf[i++] = 'E';
    buf[i++] = 'X';
    buf[i++] = 'I';
    buf[i++] = 'T';
    buf[i++] = ':';
    buf[i++] = ' ';

    unsigned int u = (unsigned int)status;
    if (status < 0) {
        buf[i++] = '-';
        u = 0u - u;
    }

    char digits[12];
    int d = 0;
    do {
        digits[d++] = (char)('0' + (u % 10u));
        u /= 10u;
    } while (u > 0u);

    while (d > 0) {
        buf[i++] = digits[--d];
    }
    buf[i++] = '\n';

    if (hwrpb_ptr) {
        srm_write_buf(buf, (size_t)i);
    }

    while (1) {
        __asm__ __volatile__("call_pal 0");
    }
}

static FILE __srm_stdio = FDEV_SETUP_STREAM(srm_putc, srm_getc, NULL, _FDEV_SETUP_RW);

#ifdef __strong_reference
#define STDIO_ALIAS(x) __strong_reference(stdin, x);
#else
#define STDIO_ALIAS(x) FILE *const x = &__srm_stdio;
#endif

FILE *const stdin  = &__srm_stdio;
STDIO_ALIAS(stdout)
STDIO_ALIAS(stderr)
