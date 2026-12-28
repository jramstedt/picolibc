/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Alpha Thread-Local Storage (_set_tls)
 */

#include <picotls.h>

void _set_tls(void *tls);

void
_set_tls(void *tls)
{
    __asm__ __volatile__(
        "mov %0, $16\n\t"
        "call_pal 0x9f"
        :
        : "r"(tls)
        : "$16", "memory"
    );
}
