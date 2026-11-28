/* Kotl Linux UEFI/PAL entry ABI v1. SPDX-License-Identifier: MIT */
#ifndef KOTL_LINUX_BOOT_H
#define KOTL_LINUX_BOOT_H
#define KOTL_LINUX_BOOT_MAGIC 0x31494645554c544bUL
#define KOTL_LINUX_BOOT_VERSION 1
#define KOTL_LINUX_BOOT_LIMIT 0x200000UL
/* All addresses are physical. R16 points here at the ELF __start entry.
 * F firmware is never called directly from K. OSF/1 PAL remains the CPU ABI. */
struct kotl_linux_boot {
    unsigned long magic,version,size;
    unsigned long arena,arena_size,fdt,fdt_size;
    unsigned long memory_map,memory_map_size,descriptor_size,descriptor_version;
    unsigned long command_line,command_line_size;
    unsigned long initrd,initrd_size,kernel,kernel_size;
    unsigned long framebuffer,framebuffer_size,width,height,pixels_per_scanline,pixel_format;
};
_Static_assert(sizeof(unsigned long)==8,"Alpha64 boot ABI");
_Static_assert(sizeof(struct kotl_linux_boot)==184,"boot ABI v1 size");
/* GRUB -> UEFI loader staging. These buffers remain allocated until EBS;
 * the loader copies them to their final kernel/initrd locations first. */
#define KOTL_LINUX_LOAD_MAGIC 0x31444c554c544f4bUL
struct kotl_linux_load {
    unsigned long magic,version,size,kernel,kernel_size,initrd,initrd_size;
    char command_line[256];
};
_Static_assert(sizeof(struct kotl_linux_load)==312,"GRUB loader ABI v1");
#endif
