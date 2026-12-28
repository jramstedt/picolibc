#include <stdint.h>
#include <stddef.h>
#include <signal.h>
#include <machine/hwrpb.h>

static int is_hwrpb_checksum_valid(const struct HWRPB* const hwrpb) {
    uint64_t computed_sum = 0;

    for (const uint64_t* hwrpb_quad = (const uint64_t *) hwrpb; hwrpb_quad < &hwrpb_ptr->q_CHKSUM; ++hwrpb_quad)
        computed_sum += *hwrpb_quad;

    return (computed_sum == hwrpb->q_CHKSUM);
}

static void post_memory_setup(void) {
    if (!hwrpb_ptr || hwrpb_ptr->q_IDENT != HWRPB_IDENT || !is_hwrpb_checksum_valid(hwrpb_ptr)) {
        __asm__ __volatile__("halt"); /* Immediate fallback to SRM terminal line */
    }
}

#define POST_MEMORY_SETUP() post_memory_setup()
#define CRT0_GET_CMDLINE  1

#include "../../crt0.h"

void __used __section(".init")
_cstart(void) {
    __start();
}

/* Last delivered FPE si_code and faulting PC (inspectable inside signal(SIGFPE, fn) handlers) */
volatile int      __alpha_last_fpe_code = 0;
volatile uint64_t __alpha_last_fpe_pc   = 0;

__attribute__((weak))
void __alpha_fpe_trap(int si_code, uint64_t fault_pc)
{
    __alpha_last_fpe_code = si_code;
    __alpha_last_fpe_pc   = fault_pc;
    raise(SIGFPE);
}

