#!/usr/bin/env python3
"""Preserve the Gentoo Alpha ISO userland; replace its boot path with UEFI/PAL."""
from pathlib import Path
import argparse,gzip,hashlib,importlib.util,lzma,struct,subprocess
ROOT=Path(__file__).resolve().parent.parent
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('iso',type=Path)
p.add_argument('--prepare-only',action='store_true')
p.add_argument('--force',action='store_true',help='rebuild even when inputs are unchanged')
a=p.parse_args();out=ROOT/'build/gentoo-uefi';out.mkdir(parents=True,exist_ok=True)
output=out/'gentoo-kotl-uefi.iso'
if a.iso.resolve()==output.resolve():raise SystemExit('input ISO must differ from generated output')
def digest(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()
iso_hash=digest(a.iso)
grub=ROOT.parent/'kotl-grub/build/grub-native/GRUBAXP64.EFI'
inputs=[Path(__file__),ROOT/'scripts/make-esp.py',ROOT/'linux73/uefi/gentoo-init']
if not a.prepare_only:inputs += [grub,ROOT/'build/linux73-uefi-loader/BOOTAXP64.EFI',ROOT/'build/linux73-uefi/vmlinux.elf']
fingerprint=hashlib.sha256((iso_hash+''.join(digest(path) for path in inputs)).encode()).hexdigest()
stamp=out/('prepare.sha256' if a.prepare_only else 'image.sha256')
target=out/'gentoo-initrd.gz' if a.prepare_only else output
if not a.force and target.exists() and stamp.exists() and stamp.read_text()==fingerprint:
    print('Unchanged:',target);raise SystemExit()
original=out/'original-initrd.gz';squash=out/'image.squashfs'
extracted=out/'extracted.sha256'
if not original.exists() or not squash.exists() or not extracted.exists() or extracted.read_text()!=iso_hash:
    original.unlink(missing_ok=True);squash.unlink(missing_ok=True)
    subprocess.run(['xorriso','-osirrox','on','-indev',str(a.iso),'-extract','/boot/gentoo.igz',str(original),'-extract','/image.squashfs',str(squash)],check=True)
    extracted.write_text(iso_hash)
raw=original.read_bytes();raw=gzip.decompress(raw) if raw[:2]==b'\x1f\x8b' else lzma.decompress(raw)
def record(name,mode,data=b'',inode=1,major=0,minor=0):
    name=name.encode()+b'\0';f=(inode,mode,0,0,1,0,len(data),0,0,major,minor,len(name),0)
    result=b'070701'+''.join(f'{v:08x}' for v in f).encode()+name
    result+=b'\0'*(-len(result)%4);result+=data;return result+b'\0'*(-len(result)%4)
# Preserve original archive records (including guest symlinks and hardlinks),
# stripping obsolete modules and replacing only /init. Never extract as host root.
init=(ROOT/'linux73/uefi/gentoo-init').read_bytes();cpio=out/'gentoo-initrd.cpio';pos=0
with cpio.open('wb') as dest:
    while raw[pos:pos+6] in (b'070701',b'070702'):
        start=pos;f=[int(raw[pos+6+i*8:pos+14+i*8],16) for i in range(13)]
        name=raw[pos+110:pos+110+f[11]-1].decode().removeprefix('./')
        at=(pos+110+f[11]+3)&~3;pos=(at+f[6]+3)&~3
        if name=='TRAILER!!!':break
        if name=='init':dest.write(record('init',0o100755,init,0x100000));continue
        if name.startswith(('lib/modules','lib/firmware')):continue
        dest.write(raw[start:pos])
    size=squash.stat().st_size;name=b'image.squashfs\0'
    f=(0x100001,0o100644,0,0,1,0,size,0,0,0,0,len(name),0)
    header=b'070701'+''.join(f'{v:08x}' for v in f).encode()+name
    dest.write(header+b'\0'*(-len(header)%4))
    with squash.open('rb') as src:
        while data:=src.read(4*1024*1024):dest.write(data)
    dest.write(b'\0'*(-size%4));dest.write(record('TRAILER!!!',0));dest.write(b'\0'*(-dest.tell()%512))
compressed=out/'gentoo-initrd.gz'
with cpio.open('rb') as src,compressed.open('wb') as dst,gzip.GzipFile(filename='',mode='wb',fileobj=dst,compresslevel=1,mtime=0) as z:
    while data:=src.read(4*1024*1024):z.write(data)
print('Prepared Gentoo initrd:',compressed,compressed.stat().st_size,flush=True)
if a.prepare_only:stamp.write_text(fingerprint);raise SystemExit()
# FAT ESP containing GRUB, its shared EFI transition loader, kernel and initrd.
spec=importlib.util.spec_from_file_location('esp',ROOT/'scripts/make-esp.py');esp=importlib.util.module_from_spec(spec);spec.loader.exec_module(esp)
esp.ESP_SECTORS=1310720;esp.FAT_SECTORS=10240
esp.DATA_SECTOR=esp.RESERVED+2*esp.FAT_SECTORS;esp.DISK_SECTORS=esp.ESP_START+esp.ESP_SECTORS+2048
config=b'''set color_normal=white/black
set color_highlight=black/light-gray
set timeout=0
set default=0
menuentry 'Gentoo Alpha on Kotl EV9 (UEFI + UNIX PAL)' {
    linux /EFI/BOOT/VMLINUX.ELF console=tty0 console=ttyS0,115200n8 fbcon=font:TER16x32 loglevel=7 kotl.gentoo.shell=1 panic=1
    initrd /EFI/BOOT/INITRD.IMG
}
'''
files={'GRUB.CFG':config,'LINUX.EFI':(ROOT/'build/linux73-uefi-loader/BOOTAXP64.EFI').read_bytes(),
       'VMLINUX.ELF':(ROOT/'build/linux73-uefi/vmlinux.elf').read_bytes(),'INITRD.IMG':compressed.read_bytes()}
esp_disk=out/'esp-disk.img';esp.build(esp_disk,grub.read_bytes(),files)
esp_partition=out/'esp.img'
with esp_disk.open('rb') as src,esp_partition.open('wb') as dst:
    src.seek(esp.ESP_START*512);left=esp.ESP_SECTORS*512
    while left:
        data=src.read(min(left,4*1024*1024));dst.write(data);left-=len(data)
# A separate output preserves the supplied ISO. GPT ESP is discoverable when
# the hybrid image is attached as a normal block device (NVMe in our tests).
output.unlink(missing_ok=True)
subprocess.run(['xorriso','-indev',str(a.iso),'-outdev',str(output),'-map',str(ROOT/'build/linux73-uefi/vmlinux.elf'),'/boot/gentoo',
                '-map',str(compressed),'/boot/gentoo.igz','-append_partition','2','0xef',str(esp_partition),'-boot_image','any','alpha_discard','-boot_image','any','appended_part_as=gpt','-commit'],check=True)
# Firmware intentionally bounds GPT scans at 128 entries. Xorriso emits 248;
# reduce only unused entries, preserving both arrays' locations and partitions.
def firmware_gpt(path):
    import zlib
    with path.open('r+b') as disk:
        disk.seek(512);primary=bytearray(disk.read(512))
        if primary[:8]!=b'EFI PART':raise ValueError('missing GPT')
        backup=struct.unpack_from('<Q',primary,32)[0]
        # Xorriso pads regular output files after its backup GPT. A block-device
        # consumer expects that header at LastBlock; discard only zero padding.
        disk.seek((backup+1)*512)
        if any(disk.read()):raise ValueError('nonzero data beyond backup GPT')
        disk.truncate((backup+1)*512)
        for lba in (1,backup):
            disk.seek(lba*512);h=bytearray(disk.read(512))
            table,count,stride=struct.unpack_from('<QII',h,72)
            if stride!=128:raise ValueError('GPT entry format')
            disk.seek(table*512);entries=disk.read(count*stride)
            if count<=128:continue
            if any(entries[128*stride:]):raise ValueError('cannot discard nonempty GPT entries')
            struct.pack_into('<I',h,80,128)
            struct.pack_into('<I',h,88,zlib.crc32(entries[:128*stride]))
            struct.pack_into('<I',h,16,0)
            size=struct.unpack_from('<I',h,12)[0]
            struct.pack_into('<I',h,16,zlib.crc32(h[:size]))
            disk.seek(lba*512);disk.write(h)
firmware_gpt(output)
(out/'SOURCE.sha256').write_text(iso_hash+'  '+a.iso.name+'\n')
stamp.write_text(fingerprint)
print(output)
