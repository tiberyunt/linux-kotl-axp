#!/usr/bin/env python3
"""Apply the maintained overlay; preserve mtimes when contents have not changed."""
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parent.parent
source=ROOT/'build/linux73-uefi-source'
patch=(ROOT/'linux73/uefi/linux.patch').read_text()
def update(target,data):
    if not target.exists() or target.read_bytes()!=data:target.write_bytes(data)
with tempfile.TemporaryDirectory(prefix='linux-uefi-patch-',dir=ROOT/'build') as temp:
    staged=Path(temp)
    names=[line[6:] for line in patch.splitlines() if line.startswith('--- a/')]
    for name in names:
        path=staged/name;path.parent.mkdir(parents=True,exist_ok=True)
        path.write_bytes((ROOT/'third_party/linux-7.3.6'/name).read_bytes())
    subprocess.run(['patch','-p1','--batch'],input=patch,text=True,cwd=staged,check=True,stdout=subprocess.DEVNULL)
    for name in names:update(source/name,(staged/name).read_bytes())
for path in (ROOT/'linux73/uefi/kernel').iterdir():
    update(source/'arch/alpha/kernel'/path.name,path.read_bytes())
update(source/'arch/alpha/kernel/kotl_boot.h',(ROOT/'linux73/uefi/boot.h').read_bytes())
