/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <fenv.h>

/* Default FPCR: Round-to-Nearest (DYN = 2 -> 0x0800000000000000ULL), traps enabled */
fenv_t _fe_dfl_env = 0x0800000000000000ULL;

int __alpha_fe_enabled = 0;