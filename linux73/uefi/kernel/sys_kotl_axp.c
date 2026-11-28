// SPDX-License-Identifier: GPL-2.0-only
/* Kotl AXP board devices. CPU privilege and exception entry are PAL services. */
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/clockchips.h>
#include <linux/clocksource.h>
#include <linux/interrupt.h>
#include <linux/dma-map-ops.h>
#include <linux/ioport.h>
#include <linux/pci.h>
#include <linux/reboot.h>
#include <linux/platform_device.h>
#include <linux/serial_8250.h>
#include <asm/io.h>
#include <asm/pci.h>
#include <asm/page.h>
#include "irq_impl.h"
#include "pci_impl.h"
#include "machvec_impl.h"
#include "kotl_axp.h"

/* Alpha's legacy DAC/direct-map ops must not bypass Kotl's requester IOMMU.
 * Reject DMA until the Kotl domain driver installs real mapping operations. */
static void *kotl_dma_alloc(struct device *dev,size_t size,dma_addr_t *handle,gfp_t gfp,unsigned long attrs){return NULL;}
static void kotl_dma_free(struct device *dev,size_t size,void *p,dma_addr_t handle,unsigned long attrs){}
static dma_addr_t kotl_dma_map(struct device *dev,phys_addr_t pa,size_t size,enum dma_data_direction dir,unsigned long attrs){return DMA_MAPPING_ERROR;}
static void kotl_dma_unmap(struct device *dev,dma_addr_t addr,size_t size,enum dma_data_direction dir,unsigned long attrs){}
static int kotl_dma_map_sg(struct device *dev,struct scatterlist *sg,int n,enum dma_data_direction dir,unsigned long attrs){return -EOPNOTSUPP;}
static void kotl_dma_unmap_sg(struct device *dev,struct scatterlist *sg,int n,enum dma_data_direction dir,unsigned long attrs){}
static int kotl_dma_supported(struct device *dev,u64 mask){return 0;}
static const struct dma_map_ops kotl_dma_blocked={.alloc=kotl_dma_alloc,.free=kotl_dma_free,
 .map_phys=kotl_dma_map,.unmap_phys=kotl_dma_unmap,.map_sg=kotl_dma_map_sg,
 .unmap_sg=kotl_dma_unmap_sg,.dma_supported=kotl_dma_supported};
static void kotl_pci_dma_gate(struct pci_dev *dev){set_dma_ops(&dev->dev,&kotl_dma_blocked);}
DECLARE_PCI_FIXUP_EARLY(PCI_ANY_ID,PCI_ANY_ID,kotl_pci_dma_gate);

extern void pcibios_claim_one_bus(struct pci_bus *bus);

/* Provisional Kotl PAL board service extension; all MMIO stays at F. */
static unsigned long pal_board(unsigned long op,unsigned long arg,unsigned long value)
{
 register unsigned long a0 asm("$16")=op,a1 asm("$17")=arg,a2 asm("$18")=value;
 register unsigned long result asm("$0");
 asm volatile("call_pal 9":"=r"(result),"+r"(a0),"+r"(a1),"+r"(a2)::"memory");
 return result;
}
static DEFINE_RAW_SPINLOCK(kotl_irq_lock);
static struct pci_controller *kotl_hose;
static struct resource kotl_io, kotl_mem32, kotl_mem64;
static u8 kotl_readb(const volatile void __iomem *p){return *(volatile u8 *)p;}
static u16 kotl_readw(const volatile void __iomem *p){return *(volatile u16 *)p;}
static u32 kotl_readl(const volatile void __iomem *p){return *(volatile u32 *)p;}
static u64 kotl_readq(const volatile void __iomem *p){return *(volatile u64 *)p;}
static void kotl_writeb(u8 v,volatile void __iomem *p){*(volatile u8 *)p=v;mb();}
static void kotl_writew(u16 v,volatile void __iomem *p){*(volatile u16 *)p=v;mb();}
static void kotl_writel(u32 v,volatile void __iomem *p){*(volatile u32 *)p=v;mb();}
static void kotl_writeq(u64 v,volatile void __iomem *p){*(volatile u64 *)p=v;mb();}
static u8 kotl_ioread8(const void __iomem *p){return kotl_readb(p);}
static u16 kotl_ioread16(const void __iomem *p){return kotl_readw(p);}
static u32 kotl_ioread32(const void __iomem *p){return kotl_readl(p);}
static u64 kotl_ioread64(const void __iomem *p){return kotl_readq(p);}
static void kotl_iowrite8(u8 v,void __iomem *p){kotl_writeb(v,p);}
static void kotl_iowrite16(u16 v,void __iomem *p){kotl_writew(v,p);}
static void kotl_iowrite32(u32 v,void __iomem *p){kotl_writel(v,p);}
static void kotl_iowrite64(u64 v,void __iomem *p){kotl_writeq(v,p);}
static void __iomem *kotl_ioremap(unsigned long p,unsigned long size){return (void __iomem *)__va(p);}
static void __iomem *kotl_ioportmap(unsigned long p){return kotl_ioremap(kotl_axp.pio+p,1);}
static void kotl_iounmap(volatile void __iomem *p){}
static int kotl_is_ioaddr(unsigned long p){return p>=PAGE_OFFSET;}
static int kotl_is_mmio(const volatile void __iomem *p){return 1;}
static void kotl_tbi(struct pci_controller *h,dma_addr_t start,dma_addr_t end){mb();}
static void irq_enable(struct irq_data *d,bool enable)
{
 unsigned long flags;unsigned word=d->irq/64;
 raw_spin_lock_irqsave(&kotl_irq_lock,flags);
 u64 mask=1ULL<<(d->irq%64),v=pal_board(0x122,word,0);
 pal_board(0x121,word,enable?v|mask:v&~mask);
 raw_spin_unlock_irqrestore(&kotl_irq_lock,flags);
}
static void kotl_irq_mask(struct irq_data *d){irq_enable(d,false);}
static void kotl_irq_unmask(struct irq_data *d){irq_enable(d,true);}
static void kotl_irq_ack(struct irq_data *d){} /* claim consumed message IRQs */
static struct irq_chip kotl_chip={.name="KAIA",.irq_ack=kotl_irq_ack,.irq_mask=kotl_irq_mask,.irq_unmask=kotl_irq_unmask};
static void kotl_interrupt(unsigned long vector)
{
 unsigned irq;
 while((irq=pal_board(0x120,0,0))!=0) {
  if(irq>=1024){pr_err("Kotl AXP: bad KAIA source %u\n",irq);break;}
  handle_irq(irq);
 }
}
static void __init kotl_init_irq(void)
{
 for(unsigned i=0;i<16;i++)pal_board(0x121,i,0);
 for(unsigned i=1;i<1024;i++)
  irq_set_chip_and_handler(i,&kotl_chip,i>=64?handle_edge_irq:handle_level_irq);
}
static u64 timer_read(struct clocksource *source){return pal_board(0x110,0,0);}
static struct clocksource kotl_clock={.name="KTIMER",.rating=400,.read=timer_read,
 .mask=CLOCKSOURCE_MASK(64),.flags=CLOCK_SOURCE_IS_CONTINUOUS};
static int next_event(unsigned long delta,struct clock_event_device *event)
{
 pal_board(0x111,timer_read(NULL)+delta,0);return 0;
}
static int kotl_timer_shutdown(struct clock_event_device *event)
{
 pal_board(0x111,~0UL,0);return 0;
}
static struct clock_event_device kotl_event={.name="KTIMER",.features=CLOCK_EVT_FEAT_ONESHOT,
 .rating=400,.irq=8,.set_next_event=next_event,.set_state_shutdown=kotl_timer_shutdown,
 .set_state_oneshot=kotl_timer_shutdown};
static irqreturn_t kotl_timer_irq(int irq,void *data)
{
 kotl_timer_shutdown(&kotl_event);kotl_event.event_handler(&kotl_event);return IRQ_HANDLED;
}
void __init kotl_axp_time_init(void)
{
 kotl_timer_shutdown(&kotl_event);
 clocksource_register_hz(&kotl_clock,kotl_axp.timer_hz);
 init_rtc_irq(kotl_timer_irq);
 kotl_event.cpumask=cpumask_of(0);
 clockevents_config_and_register(&kotl_event,kotl_axp.timer_hz,1,0x7fffffff);
}
static int config_read(struct pci_bus *bus,unsigned devfn,int where,int size,u32 *value)
{
 if(where<0 || where+size>4096 || (where&(size-1)) || (size!=1 && size!=2 && size!=4))
  return PCIBIOS_BAD_REGISTER_NUMBER;
 void __iomem *p=kotl_ioremap(kotl_axp.ecam+((u64)bus->number<<20)+(devfn<<12)+where,size);
 *value=size==1?kotl_readb(p):size==2?kotl_readw(p):kotl_readl(p);return PCIBIOS_SUCCESSFUL;
}
static int config_write(struct pci_bus *bus,unsigned devfn,int where,int size,u32 value)
{
 if(where<0 || where+size>4096 || (where&(size-1)) || (size!=1 && size!=2 && size!=4))
  return PCIBIOS_BAD_REGISTER_NUMBER;
 void __iomem *p=kotl_ioremap(kotl_axp.ecam+((u64)bus->number<<20)+(devfn<<12)+where,size);
 if(size==1)kotl_writeb(value,p);else if(size==2)kotl_writew(value,p);else kotl_writel(value,p);
 return PCIBIOS_SUCCESSFUL;
}
static struct pci_ops kotl_pci_ops={.read=config_read,.write=config_write};
static int map_irq(const struct pci_dev *dev,u8 slot,u8 pin){return pin?32+((slot+pin-1)&3):0;}
static void __init kotl_init_arch(void)
{
 kotl_hose=alloc_pci_controller();kotl_hose->index=0;
 kotl_io=(struct resource){.name="Kotl PCI I/O",.start=0,.end=0xffff,.flags=IORESOURCE_IO};
 kotl_mem32=(struct resource){.name="Kotl PCI32",.start=kotl_axp.mem32,
  .end=kotl_axp.mem32+kotl_axp.mem32_size-1,.flags=IORESOURCE_MEM};
 kotl_mem64=(struct resource){.name="Kotl PCI64",.start=kotl_axp.mem64,
  .end=kotl_axp.mem64+kotl_axp.mem64_size-1,.flags=IORESOURCE_MEM|IORESOURCE_MEM_64};
 kotl_hose->io_space=&kotl_io;kotl_hose->mem_space=&kotl_mem32;
 kotl_hose->config_space_base=(unsigned long)kotl_ioremap(kotl_axp.ecam,0);
 /* No direct DMA window: the default-deny IOMMU must be managed explicitly. */
 __direct_map_base=__direct_map_size=0;
 /* Replace Alpha's ISA COM1 defaults before console_init(), so ttyS0 keeps
  * working between bootconsole removal and the platform-driver probe. */
 if(IS_ENABLED(CONFIG_SERIAL_8250)) {
  struct uart_port port={.membase=kotl_ioremap(kotl_axp.uart,8),
   .mapbase=kotl_axp.uart,.irq=kotl_axp.uart_irq,.uartclk=kotl_axp.uart_hz,
   .iotype=UPIO_MEM,.flags=UPF_BOOT_AUTOCONF|UPF_SKIP_TEST,.line=0};
  if(early_serial_setup(&port))panic("Kotl UEFI: early UART setup");
 }
}
static void __init kotl_init_pci(void)
{
 struct pci_host_bridge *bridge=pci_alloc_host_bridge(0);
 if(!bridge)return;
 bridge->sysdata=kotl_hose;bridge->busnr=0;bridge->ops=&kotl_pci_ops;
 bridge->map_irq=map_irq;bridge->swizzle_irq=pci_common_swizzle;
 pci_add_resource(&bridge->windows,&kotl_io);
 pci_add_resource(&bridge->windows,&kotl_mem32);
 if(kotl_axp.mem64_size)pci_add_resource(&bridge->windows,&kotl_mem64);
 if(pci_scan_root_bus_bridge(bridge)){pci_free_host_bridge(bridge);return;}
 kotl_hose->bus=bridge->bus;
 /* Preserve firmware-configured BARs, including the live GOP aperture. */
 pci_add_flags(PCI_PROBE_ONLY);
 pcibios_claim_one_bus(bridge->bus);
 pci_clear_flags(PCI_PROBE_ONLY);
 pci_assign_unassigned_resources();pci_bus_add_devices(bridge->bus);
}
static int __init kotl_serial_init(void)
{
 struct plat_serial8250_port ports[2]={
  {.membase=kotl_ioremap(kotl_axp.uart,8),.mapbase=kotl_axp.uart,.irq=kotl_axp.uart_irq,
   .uartclk=kotl_axp.uart_hz,.iotype=UPIO_MEM,.flags=UPF_BOOT_AUTOCONF|UPF_SKIP_TEST}, {}};
 if(!IS_ENABLED(CONFIG_ALPHA_KOTL_AXP))return 0;
 return PTR_ERR_OR_ZERO(platform_device_register_data(NULL,"serial8250",PLAT8250_DEV_PLATFORM,
                                                     ports,sizeof(ports)));
}
arch_initcall(kotl_serial_init);
static void kotl_kill_arch(int mode)
{
    if(mode==LINUX_REBOOT_CMD_RESTART)pal_board(0x102,0,0);
    asm volatile("call_pal 0" ::: "memory");
    for(;;)cpu_relax();
}
struct alpha_machine_vector kotl_axp_mv __initmv={
 .vector_name="Kotl AXP",.nr_irqs=1024,.max_asn=255,.hae_register=&alpha_mv.hae_cache,
 .mv_readb=kotl_readb,.mv_readw=kotl_readw,.mv_readl=kotl_readl,.mv_readq=kotl_readq,
 .mv_writeb=kotl_writeb,.mv_writew=kotl_writew,.mv_writel=kotl_writel,.mv_writeq=kotl_writeq,
 .mv_ioread8=kotl_ioread8,.mv_ioread16=kotl_ioread16,.mv_ioread32=kotl_ioread32,.mv_ioread64=kotl_ioread64,
 .mv_iowrite8=kotl_iowrite8,.mv_iowrite16=kotl_iowrite16,.mv_iowrite32=kotl_iowrite32,.mv_iowrite64=kotl_iowrite64,
 .mv_ioremap=kotl_ioremap,.mv_ioportmap=kotl_ioportmap,.mv_iounmap=kotl_iounmap,
 .mv_is_ioaddr=kotl_is_ioaddr,.mv_is_mmio=kotl_is_mmio,.mv_pci_tbi=kotl_tbi,
 .kill_arch=kotl_kill_arch,
 .device_interrupt=kotl_interrupt,.init_arch=kotl_init_arch,.init_irq=kotl_init_irq,
 .init_pci=kotl_init_pci,.pci_ops=&kotl_pci_ops,.pci_map_irq=map_irq,.pci_swizzle=pci_common_swizzle,
};
