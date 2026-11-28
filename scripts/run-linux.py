#!/usr/bin/env python3
"""Run the Kotl UEFI Linux images, optionally checking real Gentoo userland."""
import argparse
import os
from pathlib import Path
import selectors
import re
import subprocess
import time
import tempfile

ROOT = Path(__file__).resolve().parent.parent
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--gentoo', action='store_true')
p.add_argument('--test', action='store_true')
p.add_argument('--headless', action='store_true')
p.add_argument('--resolution', default='1920x1080', choices=['1024x768', '1920x1080', '2560x1440', '3840x2160'])
p.add_argument('--timeout', type=int, default=600)
p.add_argument('--screenshot', type=Path, help='save a PNG after a successful --test')
a = p.parse_args()
if a.screenshot and not a.test:
    p.error('--screenshot requires --test')
image = ROOT / ('build/gentoo-uefi/gentoo-kotl-uefi.iso' if a.gentoo else 'build/linux73-uefi/linux.img')
qemu = ROOT.parent / 'kotl-qemu/build/qemu-kotl/qemu-system-alpha'
firmware = ROOT.parent / 'kotl-edk2/build/edk2-flash/kotl-edk2-flash.bin'
for path in (image, qemu, firmware):
    if not path.exists():
        p.error(f'missing {path}; build it first')
x, y = a.resolution.split('x')
command = [str(qemu), '-M', 'kotl-ev9,part=21564', '-m', '2G' if a.gentoo else '512M',
           '-display', 'none' if a.headless or a.test else 'cocoa', '-serial', 'stdio',
           '-monitor', 'none', '-nic', 'none', '-no-reboot', '-bios', str(firmware),
           '-drive', f'if=none,id=boot,format=raw,file={image},snapshot=on',
           '-device', 'nvme,drive=boot,serial=kotl-linux,addr=1',
           '-device', f'bochs-display,addr=2,vgamem=64M,refresh_rate=50000,xres={x},yres={y}']
if not a.test:
    raise SystemExit(subprocess.call(command))
if not a.gentoo:
    p.error('--test currently checks the Gentoo image; use --gentoo')
log = image.parent / 'gentoo-test.log'
monitor = None
if a.screenshot:
    monitor = tempfile.TemporaryDirectory(prefix='kotl-screen-')
    pipe = Path(monitor.name) / 'monitor'
    for suffix in ('.in', '.out'):
        os.mkfifo(str(pipe) + suffix)
    monitor_out = os.open(str(pipe) + '.out', os.O_RDONLY | os.O_NONBLOCK)
    monitor_in = os.open(str(pipe) + '.in', os.O_RDWR | os.O_NONBLOCK)
    command[command.index('-monitor') + 1] = 'pipe:' + str(pipe)
process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
selector = selectors.DefaultSelector()
selector.register(process.stdout, selectors.EVENT_READ)
text = ''
sent = False
deadline = time.monotonic() + a.timeout
# Split marker literals prevent terminal command echo from satisfying the test.
probe = b"printf '\\nKOTL_'; printf 'BASH_OK\\n'; uname -r; getconf GNU_LIBC_VERSION; if test -r /sys/class/graphics/fb0/name; then cat /sys/class/graphics/fb0/name; printf 'KOTL_'; printf 'FB_OK\\n'; fi; dmesg | tail -80; printf 'KOTL_'; printf 'USERLAND_DONE\\n'\n"
try:
    with log.open('wb') as output:
        while time.monotonic() < deadline:
            for key, _ in selector.select(timeout=1):
                chunk = key.fileobj.read1(65536)
                if not chunk:
                    raise RuntimeError(f'QEMU exited before userland verification; see {log}')
                output.write(chunk)
                output.flush()
                text += chunk.decode(errors='replace')
            if not sent and 'KOTL GENTOO ROOT READY' in text:
                # switch_root and bash finish starting before accepting commands.
                time.sleep(2)
                process.stdin.write(probe)
                process.stdin.flush()
                sent = True
            if 'KOTL_BASH_OK' in text and re.search(r'glibc [0-9]+\.[0-9]+', text) and 'KOTL_USERLAND_DONE' in text and 'KOTL_FB_OK' in text and '7.3.6' in text:
                if a.screenshot:
                    path = a.screenshot.resolve()
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.unlink(missing_ok=True)
                    quoted = str(path).replace('\\', '\\\\').replace('"', '\\"')
                    os.write(monitor_in, f'screendump "{quoted}" -f png\n'.encode())
                    for _ in range(50):
                        time.sleep(0.1)
                        if path.exists():
                            png = path.read_bytes()
                            if png.endswith(b'IEND\xaeB`\x82'):
                                dimensions = tuple(int.from_bytes(png[n:n+4], 'big') for n in (16,20))
                                if dimensions != (int(x), int(y)):
                                    raise RuntimeError(f'GOP screenshot is {dimensions}, expected {x}x{y}')
                                break
                    else:
                        raise RuntimeError('QEMU did not produce the requested screenshot')
                print(f'PASS: Gentoo bash, Linux 7.3.6, glibc and GOP framebuffer under GRUB/UEFI/UNIX PAL; {log}')
                break
            if 'Kernel panic' in text or 'Unable to handle kernel' in text:
                raise RuntimeError(f'kernel boot failed; see {log}')
        else:
            raise RuntimeError(f'boot test timed out after {a.timeout}s; see {log}')
finally:
    selector.close()
    process.terminate()
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
    if monitor:
        os.close(monitor_in)
        os.close(monitor_out)
        monitor.cleanup()
