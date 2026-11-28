// SPDX-License-Identifier: GPL-2.0-only
/* Platform information comes from UEFI + FDT; Alpha PAL remains the CPU ABI. */
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/console.h>
#include <linux/libfdt.h>
#include <linux/memblock.h>
#include <linux/string.h>
#include <linux/sizes.h>
#include <linux/initrd.h>
#include <linux/platform_device.h>
#include <linux/platform_data/simplefb.h>
#include <asm/hwrpb.h>
#include <asm/page.h>
#include <asm/setup.h>
#include "kotl_axp.h"
#include "kotl_boot.h"

unsigned long __initdata kotl_axp_boot_params;
struct kotl_axp_platform kotl_axp;
static struct kotl_linux_boot boot;
/* Existing Alpha /proc/cpuinfo, scheduler and PCB setup use these types.
 * This object is kernel-owned bookkeeping, never a firmware HWRPB/CRB ABI. */
static struct { struct hwrpb_struct h; struct percpu_struct cpu; } cpu_info;
struct kotl_efi_descriptor { u32 type,pad; u64 physical,virtual,pages,attributes; };
static struct kotl_efi_descriptor map[1024];
static unsigned map_count;
static void early_write(struct console *con,const char *s,unsigned len)
{
    while(len--) {
        register unsigned long a0 asm("$16")=0x100;
        register unsigned long a1 asm("$17")=(unsigned char)*s++;
        asm volatile("call_pal 9":"+r"(a0),"+r"(a1)::"$0","memory");
    }
}
static struct console kotl_console={.name="kotl",.write=early_write,
    .flags=CON_PRINTBUFFER|CON_BOOT,.index=-1};
static bool __init in_arena(unsigned long pa,unsigned long size)
{
    return pa>=boot.arena && size<=boot.arena_size && pa-boot.arena<=boot.arena_size-size;
}
static bool in_ram(u64 pa,u64 size)
{
    return pa>=kotl_axp.ram_base && size<=kotl_axp.ram_size &&
           pa-kotl_axp.ram_base<=kotl_axp.ram_size-size;
}
static int __init device(const void *fdt,const char *compatible)
{
    int node=fdt_node_offset_by_compatible(fdt,-1,compatible);
    if(node<0)panic("Kotl UEFI: missing FDT device %s",compatible);
    return node;
}
static u64 __init address(const void *fdt,int node)
{
    int len;const fdt64_t *p=fdt_getprop(fdt,node,"reg",&len);
    if(!p || len!=16)panic("Kotl UEFI: invalid device reg");
    return fdt64_ld(p);
}
static u32 __init cell(const void *fdt,int node,const char *name)
{
    int len;const fdt32_t *p=fdt_getprop(fdt,node,name,&len);
    if(!p || len!=4)panic("Kotl UEFI: missing FDT %s",name);
    return fdt32_to_cpu(*p);
}
static bool reclaimable(const struct kotl_efi_descriptor *d)
{
    return !(d->attributes&(1ULL<<63)) &&
        (d->type==1 || d->type==2 || d->type==3 || d->type==4 || d->type==7);
}
static bool __init valid_fdt(const void *fdt,unsigned long size)
{
    if(fdt_check_header(fdt) || fdt_totalsize(fdt)!=size)return false;
    int offset=0,next=0,depth=0;
    for(unsigned steps=0;steps<size/4;steps++) {
        u32 tag=fdt_next_tag(fdt,offset,&next);
        if(next<0 || next<=offset || next>size)return false;
        if(tag==FDT_BEGIN_NODE){if(++depth>64)return false;}
        else if(tag==FDT_END_NODE){if(--depth<0)return false;}
        else if(tag==FDT_PROP) {
            int len;const struct fdt_property *p=fdt_get_property_by_offset(fdt,offset,&len);
            if(!p || !depth || !fdt_get_string(fdt,fdt32_to_cpu(p->nameoff),&len) || len<0)return false;
        } else if(tag==FDT_END)return depth==0;
        else if(tag!=FDT_NOP)return false;
        offset=next;
    }
    return false;
}
void __init kotl_axp_prepare_boot(void)
{
    register_console(&kotl_console);
    if(kotl_axp_boot_params<0x101000000UL || kotl_axp_boot_params>=0x20000000000UL)
        panic("Kotl UEFI: invalid boot block pointer");
    memcpy(&boot,__va(kotl_axp_boot_params),sizeof(boot));
    if(boot.magic!=KOTL_LINUX_BOOT_MAGIC || boot.version!=1 || boot.size!=sizeof(boot) ||
       !boot.arena_size || boot.arena_size>KOTL_LINUX_BOOT_LIMIT+8192 ||
       boot.arena+boot.arena_size<boot.arena || !in_arena(kotl_axp_boot_params,sizeof(boot)) ||
       !in_arena(boot.fdt,boot.fdt_size) || boot.fdt_size<40 || boot.fdt_size>SZ_1M ||
       !in_arena(boot.memory_map,boot.memory_map_size) || boot.descriptor_version!=1 ||
       boot.descriptor_size<40 || boot.descriptor_size>4096 || !boot.memory_map_size ||
       boot.memory_map_size%boot.descriptor_size ||
       boot.memory_map_size/boot.descriptor_size>ARRAY_SIZE(map) ||
       !in_arena(boot.command_line,boot.command_line_size) || !boot.command_line_size ||
       boot.command_line_size>COMMAND_LINE_SIZE)
        panic("Kotl UEFI: invalid boot block");
    const void *fdt=__va(boot.fdt);
    if(!valid_fdt(fdt,boot.fdt_size) ||
       fdt_node_check_compatible(fdt,0,"kotl,ev9-qemu-draft02") ||
       fdt_address_cells(fdt,0)!=2 || fdt_size_cells(fdt,0)!=2)
        panic("Kotl UEFI: invalid device tree");
    int len,node=fdt_node_offset_by_prop_value(fdt,-1,"device_type","memory",7);
    const fdt64_t *ram=fdt_getprop(fdt,node,"reg",&len);
    if(!ram || len!=16 || fdt_node_offset_by_prop_value(fdt,node,"device_type","memory",7)>=0)
        panic("Kotl UEFI: unsupported RAM description");
    kotl_axp.ram_base=fdt64_ld(ram);kotl_axp.ram_size=fdt64_ld(ram+1);
    if(kotl_axp.ram_base!=0x100000000ULL || kotl_axp.ram_size<SZ_64M ||
       kotl_axp.ram_size>SZ_128G || !IS_ALIGNED(kotl_axp.ram_size,PAGE_SIZE) ||
       !in_ram(boot.arena,boot.arena_size) || !in_ram(boot.kernel,boot.kernel_size) ||
       (boot.initrd_size && !in_ram(boot.initrd,boot.initrd_size)))
        panic("Kotl UEFI: invalid RAM/loader ranges");
    const char *cmd=__va(boot.command_line);
    if(cmd[boot.command_line_size-1] || strnlen(cmd,boot.command_line_size)!=boot.command_line_size-1)
        panic("Kotl UEFI: invalid command line");
    strscpy(COMMAND_LINE,cmd,COMMAND_LINE_SIZE);
    INITRD_START=boot.initrd_size?(unsigned long)__va(boot.initrd):0;
    INITRD_SIZE=boot.initrd_size;
    map_count=boot.memory_map_size/boot.descriptor_size;
    for(unsigned i=0;i<map_count;i++) {
        memcpy(&map[i],__va(boot.memory_map+i*boot.descriptor_size),sizeof(map[i]));
        struct kotl_efi_descriptor *d=&map[i];
        if(!d->pages || d->pages>(~0ULL>>12) || !IS_ALIGNED(d->physical,4096) ||
           d->physical+d->pages*4096<d->physical)
            panic("Kotl UEFI: invalid memory descriptor");

    }
    /* UEFI does not require descriptor ordering. Sort, then reject overlap. */
    for(unsigned i=1;i<map_count;i++) {
        struct kotl_efi_descriptor d=map[i];unsigned j=i;
        while(j && map[j-1].physical>d.physical){map[j]=map[j-1];j--;}
        map[j]=d;
    }
    for(unsigned i=1;i<map_count;i++)if(map[i].physical<map[i-1].physical+map[i-1].pages*4096)
        panic("Kotl UEFI: overlapping memory descriptors");
    kotl_axp.kaia=address(fdt,device(fdt,"kotl,kaia-draft01"));
    kotl_axp.timer=address(fdt,device(fdt,"kotl,ktimer-draft01"));
    kotl_axp.timer_hz=cell(fdt,device(fdt,"kotl,ktimer-draft01"),"clock-frequency");
    int chosen=fdt_path_offset(fdt,"/chosen");
    const char *stdout_path=fdt_getprop(fdt,chosen,"stdout-path",&len);
    char path[128];
    if(!stdout_path || len<=0 || len>sizeof(path) || stdout_path[len-1])
        panic("Kotl UEFI: invalid stdout-path");
    strscpy(path,stdout_path,sizeof(path));char *colon=strchr(path,':');if(colon)*colon=0;
    node=fdt_path_offset(fdt,path);
    if(node<0 || fdt_node_check_compatible(fdt,node,"ns16550a"))panic("Kotl UEFI: invalid console");
    kotl_axp.uart=address(fdt,node);kotl_axp.uart_hz=cell(fdt,node,"clock-frequency");
    const fdt32_t *interrupt=fdt_getprop(fdt,node,"interrupts",&len);
    if(!interrupt || len!=8)panic("Kotl UEFI: invalid UART interrupt");
    kotl_axp.uart_irq=fdt32_to_cpu(*interrupt);
    node=device(fdt,"pci-host-ecam-generic");kotl_axp.ecam=address(fdt,node);
    const fdt32_t *ranges=fdt_getprop(fdt,node,"ranges",&len);
    if(!ranges || len%28)panic("Kotl UEFI: invalid PCI windows");
    for(int i=0;i<len/4;i+=7) {
        u32 type=fdt32_to_cpu(ranges[i])&0x03000000;
        u64 base=((u64)fdt32_to_cpu(ranges[i+3])<<32)|fdt32_to_cpu(ranges[i+4]);
        u64 size=((u64)fdt32_to_cpu(ranges[i+5])<<32)|fdt32_to_cpu(ranges[i+6]);
        if(type==0x01000000)kotl_axp.pio=base;
        if(type==0x02000000){kotl_axp.mem32=base;kotl_axp.mem32_size=size;}
        if(type==0x03000000){kotl_axp.mem64=base;kotl_axp.mem64_size=size;}
    }
    node=fdt_path_offset(fdt,"/cpus/cpu@0");
    u32 part=cell(fdt,node,"kotl,part-id"),hz=cell(fdt,node,"clock-frequency");
    if(part<1 || part>3 || !hz)panic("Kotl UEFI: invalid CPU description");
    struct hwrpb_struct *h=&cpu_info.h;
    h->size=sizeof(cpu_info);h->pagesize=PAGE_SIZE;h->pa_bits=44;h->max_asn=255;
    h->sys_type=1000;h->nr_processors=1;h->processor_size=sizeof(cpu_info.cpu);
    h->processor_offset=offsetof(typeof(cpu_info),cpu);h->cycle_freq=hz;h->intr_freq=HZ*4096;
    memcpy(h->ssn,"Kotl UEFI",10);cpu_info.cpu.type=EV67_CPU;
    hwrpb=h;hwrpb_update_checksum(h);alpha_using_srm=alpha_using_qemu=0;
    pr_info("Kotl UEFI: imported %u memory descriptors; DTB RAM %llx+%llx, part %u, clock %u Hz\n",
            map_count,kotl_axp.ram_base,kotl_axp.ram_size,part,hz);
    pr_info("Kotl UEFI: UART %llx, KAIA %llx, KTIMER %llx, PCI ECAM %llx\n",
            kotl_axp.uart,kotl_axp.kaia,kotl_axp.timer,kotl_axp.ecam);
    if(boot.framebuffer && (boot.pixel_format>1 || !boot.width || !boot.height ||
       boot.width>16384 || boot.height>16384 || boot.pixels_per_scanline<boot.width ||
       boot.pixels_per_scanline>16384 || boot.framebuffer_size<boot.pixels_per_scanline*boot.height*4 ||
       boot.framebuffer+boot.framebuffer_size<boot.framebuffer))panic("Kotl UEFI: invalid GOP geometry");
    if(boot.framebuffer)
        pr_info("Kotl UEFI: GOP %lux%lu stride %lu at %lx (%lu bytes), format %lu\n",
                boot.width,boot.height,boot.pixels_per_scanline,boot.framebuffer,
                boot.framebuffer_size,boot.pixel_format);
}
void __init kotl_axp_setup_memory(void *kernel_end)
{
    if(memblock_add(kotl_axp.ram_base,kotl_axp.ram_size) ||
       memblock_reserve(kotl_axp.ram_base,kotl_axp.ram_size))panic("Kotl UEFI: RAM registration");
    for(unsigned i=0;i<map_count;i++) {
        struct kotl_efi_descriptor *d=&map[i];
        u64 start=max(d->physical,kotl_axp.ram_base);
        u64 end=min(d->physical+d->pages*4096,kotl_axp.ram_base+kotl_axp.ram_size);
        start=ALIGN(start,PAGE_SIZE);end=ALIGN_DOWN(end,PAGE_SIZE);
        if(start<end && reclaimable(d))memblock_phys_free(start,end-start);
    }
    /* UEFI ownership decides usable RAM; explicit live loader/kernel data
     * stays reserved even though LoaderCode/Data are otherwise reclaimable. */
    memblock_reserve(boot.kernel,boot.kernel_size);
    memblock_reserve(boot.arena,boot.arena_size);
    if(boot.initrd_size)memblock_reserve(boot.initrd,boot.initrd_size);
    if(boot.framebuffer)memblock_reserve(boot.framebuffer,boot.framebuffer_size);
    initrd_start=INITRD_START;initrd_end=initrd_start+INITRD_SIZE;
    pr_info("Kotl UEFI: memory ownership imported; firmware/runtime and live boot ranges reserved\n");
}
int kotl_axp_page_is_ram(unsigned long pfn)
{
    u64 pa=(u64)pfn<<PAGE_SHIFT;
    if(!in_ram(pa,PAGE_SIZE))return 0;
    for(unsigned i=0;i<map_count;i++)if(pa>=map[i].physical &&
       pa-map[i].physical<map[i].pages*4096)return reclaimable(&map[i]);
    return 0;
}

static int __init kotl_uefi_framebuffer(void)
{
    if(!boot.framebuffer)return 0;
    struct simplefb_platform_data data={.width=boot.width,.height=boot.height,
        .stride=boot.pixels_per_scanline*4,.format=boot.pixel_format?"x8r8g8b8":"x8b8g8r8"};
    struct resource res={.start=boot.framebuffer,.end=boot.framebuffer+boot.framebuffer_size-1,
        .flags=IORESOURCE_MEM};
    return PTR_ERR_OR_ZERO(platform_device_register_resndata(NULL,"simple-framebuffer",0,
            &res,1,&data,sizeof(data)));
}
arch_initcall(kotl_uefi_framebuffer);
