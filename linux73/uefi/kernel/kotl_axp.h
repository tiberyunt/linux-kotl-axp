/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _ALPHA_KOTL_AXP_H
#define _ALPHA_KOTL_AXP_H
#include <linux/types.h>
#include <asm/machvec.h>
struct kotl_axp_platform {
 u64 ram_base, ram_size, kaia, timer, uart, ecam, pio, mem32, mem32_size, mem64, mem64_size;
 u32 timer_hz, uart_hz, uart_irq;
};
extern struct kotl_axp_platform kotl_axp;
extern unsigned long kotl_axp_boot_params;
void __init kotl_axp_setup_memory(void *kernel_end);
int kotl_axp_page_is_ram(unsigned long pfn);
extern struct alpha_machine_vector kotl_axp_mv;
void __init kotl_axp_prepare_boot(void);
void __init kotl_axp_time_init(void);
#endif
