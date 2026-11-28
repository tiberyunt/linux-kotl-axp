/* UEFI file loader -> resident UNIX PAL -> Linux/Alpha. SPDX-License-Identifier: MIT */
#include "efi.h"
#include "efi-storage.h"
#include "efi-graphics.h"
#include "efi-kotl-pal.h"
#include "boot.h"
#define KSEG 0xfffffc0000000000UL
#define KERNEL_PA 0x104000000UL
extern void *memcpy(void *,const void *,size_t);
extern void *memset(void *,int,size_t);
typedef struct { unsigned char id[16];uint16_t type,machine;uint32_t version;
    uint64_t entry,phoff,shoff;uint32_t flags;uint16_t ehsize,phsize,phnum,shsize,shnum,shstr; } ELF;
typedef struct { uint32_t type,flags;uint64_t offset,va,pa,filesz,memsz,align; } PHDR;
static const unsigned char *staged_kernel;
static uint64_t staged_size;
static EFI_STATUS read_at(EFI_FILE_PROTOCOL *f,uint64_t offset,void *dest,UINTN size)
{
    if(staged_kernel) {
        if(offset>staged_size || size>staged_size-offset)return EFI_LOAD_ERROR;
        memcpy(dest,staged_kernel+offset,size);return EFI_SUCCESS;
    }
    EFI_STATUS s=f->SetPosition(f,offset);if(s)return s;
    UINTN got=size;s=f->Read(f,&got,dest);
    return s?s:got==size?EFI_SUCCESS:EFI_LOAD_ERROR;
}
static void *fdt_table(EFI_SYSTEM_TABLE *st)
{
    static EFI_GUID guid={0xb1b621d5,0xf19c,0x41a5,{0x83,0x0b,0xd9,0x15,0x2c,0x69,0xaa,0xe0}};
    for(UINTN i=0;i<st->NumberOfTableEntries;i++) {
        unsigned n=0;const uint8_t *a=(void *)&guid,*b=(void *)&st->ConfigurationTable[i].VendorGuid;
        while(n<sizeof(guid) && a[n]==b[n])n++;
        if(n==sizeof(guid))return st->ConfigurationTable[i].VendorTable;
    }
    return 0;
}
static uint32_t be32(const void *p)
{
    const uint8_t *v=p;return (uint32_t)v[0]<<24|(uint32_t)v[1]<<16|(uint32_t)v[2]<<8|v[3];
}
EFI_STATUS efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *st)
{
    EFI_BOOT_SERVICES *bs=st->BootServices;EFI_STATUS s;
    EFI_GUID pal_guid=EFI_KOTL_PAL_PROTOCOL_GUID,fs_guid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    EFI_GUID image_guid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
    EFI_KOTL_PAL_PROTOCOL *pal=0;EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs=0;
    EFI_LOADED_IMAGE_PROTOCOL *loaded=0;EFI_FILE_PROTOCOL *root=0,*file=0;
    EFI_PHYSICAL_ADDRESS kernel=0,arena=0;UINTN kernel_pages=0;int initrd_owned=0;
    s=bs->LocateProtocol(&pal_guid,0,(void **)&pal);if(s)return s;
    KOTL_PAL_INFO capabilities;
    s=pal->GetInfo(pal,&capabilities);if(s)return s;
    if(capabilities.ppi!=0x10000 || capabilities.personality!=1 ||
       capabilities.resident_image!=1 || !(capabilities.supported_models&4))return EFI_UNSUPPORTED;
    void *dtb=fdt_table(st);
    if(!dtb || be32(dtb)!=0xd00dfeed)return EFI_NOT_FOUND;
    uint32_t fdt_size=be32((uint8_t *)dtb+4);
    if(fdt_size<40 || fdt_size>0x100000)return EFI_LOAD_ERROR;
    if(!bs->HandleProtocol(image,&image_guid,(void **)&loaded) && loaded->DeviceHandle)
        bs->HandleProtocol(loaded->DeviceHandle,&fs_guid,(void **)&fs);
    const struct kotl_linux_load *options=0;
    if(loaded && loaded->LoadOptionsSize==sizeof(struct kotl_linux_load) && loaded->LoadOptions &&
       ((struct kotl_linux_load *)loaded->LoadOptions)->magic==KOTL_LINUX_LOAD_MAGIC) {
        options=loaded->LoadOptions;
        if(options->version!=1 || options->size!=sizeof(*options) || !options->kernel ||
           !options->kernel_size || options->kernel_size>0x4000000 ||
           options->kernel+options->kernel_size<options->kernel ||
           options->initrd_size>0x10000000 || (options->initrd_size && !options->initrd) ||
           options->initrd+options->initrd_size<options->initrd)return EFI_INVALID_PARAMETER;
        staged_kernel=(void *)options->kernel;staged_size=options->kernel_size;
    }
    if(!options && !fs){s=bs->LocateProtocol(&fs_guid,0,(void **)&fs);if(s)return s;}
    if(!options) {
        s=fs->OpenVolume(fs,&root);if(s)return s;
        s=root->Open(root,&file,u"\\EFI\\BOOT\\VMLINUX.ELF",EFI_FILE_MODE_READ,0);if(s)goto out;
    }
    ELF elf;PHDR ph[16];
    s=read_at(file,0,&elf,sizeof(elf));if(s)goto out;
    if(elf.id[0]!=0x7f || elf.id[1]!='E' || elf.id[2]!='L' || elf.id[3]!='F' ||
       elf.id[4]!=2 || elf.id[5]!=1 || elf.id[6]!=1 || elf.type!=2 || elf.machine!=0x9026 ||
       elf.version!=1 || elf.ehsize!=sizeof(ELF) || elf.phsize!=sizeof(PHDR) || !elf.phnum || elf.phnum>16 ||
       elf.phoff>0x10000 || elf.entry<KSEG+KERNEL_PA || (elf.entry&3)) {s=EFI_LOAD_ERROR;goto out;}
    s=read_at(file,elf.phoff,ph,elf.phnum*sizeof(PHDR));if(s)goto out;
    uint64_t end=KERNEL_PA;int executable=0;
    for(unsigned i=0;i<elf.phnum;i++)if(ph[i].type==1) {
        PHDR *p=&ph[i];uint64_t dest=p->va-KSEG;
        if(p->va<KSEG || dest<KERNEL_PA+0x10000 || p->memsz>0x6000000 ||
           dest+p->memsz<dest || dest+p->memsz>KERNEL_PA+0x6000000 ||
           p->filesz>p->memsz || p->offset+p->filesz<p->offset) {s=EFI_LOAD_ERROR;goto out;}
        if(dest+p->memsz>end)end=dest+p->memsz;
        if((p->flags&1) && elf.entry>=p->va && elf.entry-p->va<p->filesz)executable=1;
    }
    if(!executable){s=EFI_LOAD_ERROR;goto out;}
    kernel=KERNEL_PA;kernel_pages=(end-KERNEL_PA+8191)/8192*2+4;
    s=bs->AllocatePages(AllocateAddress,EfiLoaderCode,kernel_pages,&kernel);if(s){kernel=0;goto out;}
    memset((void *)kernel,0,kernel_pages*4096);
    for(unsigned i=0;i<elf.phnum;i++)if(ph[i].type==1) {
        s=read_at(file,ph[i].offset,(void *)(ph[i].va-KSEG),ph[i].filesz);if(s)goto out;
    }
    if(file){file->Close(file);file=0;}
    s=bs->AllocatePages(AllocateAnyPages,EfiLoaderData,(KOTL_LINUX_BOOT_LIMIT+8192)/4096,&arena);
    if(s)goto out;
    memset((void *)arena,0,KOTL_LINUX_BOOT_LIMIT+8192);
    uint64_t aligned=(arena+8191)&~8191UL;
    struct kotl_linux_boot *b=(void *)aligned;
    *b=(struct kotl_linux_boot){.magic=KOTL_LINUX_BOOT_MAGIC,.version=1,.size=sizeof(*b),
        .arena=arena,.arena_size=KOTL_LINUX_BOOT_LIMIT+8192,.fdt=aligned+0x2000,.fdt_size=fdt_size,
        .memory_map=aligned+0x140000,.command_line=aligned+0x160000,
        .kernel=kernel,.kernel_size=kernel_pages*4096};
    memcpy((void *)b->fdt,dtb,fdt_size);
    char *cmd=(void *)b->command_line;
    static const char default_cmd[]="console=ttyS0,115200n8 keep_bootcon loglevel=7 panic=1";
    memcpy(cmd,default_cmd,sizeof(default_cmd));b->command_line_size=sizeof(default_cmd);
    if(options) {
        unsigned n=0;while(n<sizeof(options->command_line) && options->command_line[n])n++;
        if(n==sizeof(options->command_line)){s=EFI_INVALID_PARAMETER;goto out;}
        if(n){memcpy(cmd,options->command_line,n+1);b->command_line_size=n+1;}
    } else if(loaded && loaded->LoadOptions && loaded->LoadOptionsSize>=2 && !(loaded->LoadOptionsSize&1)) {
        const CHAR16 *p=loaded->LoadOptions;unsigned n=0;
        while(n+1<256 && n<loaded->LoadOptionsSize/2 && p[n] && p[n]<128){cmd[n]=(char)p[n];n++;}
        if(n && n<loaded->LoadOptionsSize/2 && !p[n]){cmd[n]=0;b->command_line_size=n+1;}
        else {s=EFI_INVALID_PARAMETER;goto out;}
    }
    /* Optional external initramfs; firmware filesystem access ends before EBS. */
    if(options) {
        s=EFI_NOT_FOUND;
        if(options->initrd_size) {
            b->initrd=options->initrd;b->initrd_size=options->initrd_size;
        }
    } else s=root->Open(root,&file,u"\\EFI\\BOOT\\INITRD.IMG",EFI_FILE_MODE_READ,0);
    if(!s) {
        EFI_GUID guid=EFI_FILE_INFO_ID;uint8_t meta[512];UINTN size=sizeof(meta);
        s=file->GetInfo(file,&guid,&size,meta);if(s)goto out;
        uint64_t bytes=((EFI_FILE_INFO *)meta)->FileSize;
        if(!bytes || bytes>0x10000000){s=EFI_LOAD_ERROR;goto out;}
        EFI_PHYSICAL_ADDRESS address=0;
        s=bs->AllocatePages(AllocateAnyPages,EfiLoaderData,(bytes+8191)/8192*2,&address);if(s)goto out;
        b->initrd=address;b->initrd_size=bytes;initrd_owned=1;
        s=read_at(file,0,(void *)address,bytes);if(s)goto out;
        file->Close(file);file=0;
    } else if(s!=EFI_NOT_FOUND)goto out;
    EFI_GUID gop_guid=EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;EFI_GRAPHICS_OUTPUT_PROTOCOL *gop=0;
    if(!bs->LocateProtocol(&gop_guid,0,(void **)&gop) && gop->Mode && gop->Mode->Info &&
       gop->Mode->Info->PixelFormat<2) {
        b->framebuffer=gop->Mode->FrameBufferBase;b->framebuffer_size=gop->Mode->FrameBufferSize;
        b->width=gop->Mode->Info->HorizontalResolution;b->height=gop->Mode->Info->VerticalResolution;
        b->pixels_per_scanline=gop->Mode->Info->PixelsPerScanLine;b->pixel_format=gop->Mode->Info->PixelFormat;
    }
    if(root){root->Close(root);root=0;}
    uint64_t page_root=aligned+0x180000;
    KOTL_OS_HANDOFF h={KOTL_HANDOFF_MAGIC,1,sizeof(h),elf.entry,KSEG+aligned+0x200000,0,
                      page_root|6,(page_root+4096)|6,{aligned,0,0,0,0,0}};
    KOTL_PAL_ENTER enter=0;void *context=0;
    __asm__ volatile("mb;call_pal 0x86":::"memory");
    s=pal->Activate(pal,1,2,&h,sizeof(h),&enter,&context);if(s)goto out;
    st->ConOut->OutputString(st->ConOut,u"Starting Linux with UEFI memory map + device tree through UNIX PAL\r\n");
    for(unsigned attempt=0;attempt<3;attempt++) {
        UINTN bytes=0x10000,key,stride;uint32_t version;
        s=bs->GetMemoryMap(&bytes,(void *)b->memory_map,&key,&stride,&version);if(s)goto out;
        b->memory_map_size=bytes;b->descriptor_size=stride;b->descriptor_version=version;
#ifdef TEST_BAD_BOOT_VERSION
        b->version=99;
#endif
        s=bs->ExitBootServices(image,key);
        if(!s)return enter(context);
        if(s!=EFI_INVALID_PARAMETER)goto out;
    }
out:
    if(file)file->Close(file);
    if(root)root->Close(root);
    if(arena) {
        struct kotl_linux_boot *b=(void *)((arena+8191)&~8191UL);
        if(b->initrd && initrd_owned)bs->FreePages(b->initrd,(b->initrd_size+8191)/8192*2);
        bs->FreePages(arena,(KOTL_LINUX_BOOT_LIMIT+8192)/4096);
    }
    if(kernel)bs->FreePages(kernel,kernel_pages);
    st->ConOut->OutputString(st->ConOut,u"Kotl Linux loader failed\r\n");
    return s;
}
