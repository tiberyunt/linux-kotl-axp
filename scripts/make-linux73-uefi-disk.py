#!/usr/bin/env python3
"""Create the UEFI loader + PAL Linux ELF ESP; optional external initramfs."""
import argparse
import importlib.util
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
spec=importlib.util.spec_from_file_location('esp',ROOT/'scripts/make-esp.py')
esp=importlib.util.module_from_spec(spec);spec.loader.exec_module(esp)
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--loader',type=Path,default=ROOT/'build/linux73-uefi-loader/BOOTAXP64.EFI')
p.add_argument('--kernel',type=Path,default=ROOT/'build/linux73-uefi/vmlinux.elf')
p.add_argument('--initrd',type=Path)
p.add_argument('--grub',action='store_true')
p.add_argument('--cmdline',default='console=ttyS0,115200n8 loglevel=7 panic=1')
p.add_argument('--output',type=Path,default=ROOT/'build/linux73-uefi/linux.img')
a=p.parse_args();files={'VMLINUX.ELF':a.kernel.read_bytes()}
if a.initrd:files['INITRD.IMG']=a.initrd.read_bytes()
application=a.loader.read_bytes()
if a.grub:
    files['LINUX.EFI']=application
    config='set color_normal=white/black\nset color_highlight=black/light-gray\nset timeout=0\nset default=0\nmenuentry \'Kotl Linux UEFI/DTB\' {\n    linux /EFI/BOOT/VMLINUX.ELF '+a.cmdline+'\n'
    if a.initrd:config+='    initrd /EFI/BOOT/INITRD.IMG\n'
    files['GRUB.CFG']=(config+'}\n').encode()
    application=(ROOT.parent/'kotl-grub/build/grub-native/GRUBAXP64.EFI').read_bytes()
esp.build(a.output,application,files)
print(a.output)
