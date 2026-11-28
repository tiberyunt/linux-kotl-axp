.DEFAULT_GOAL := kernel
GENTOO_ISO ?= ../../install-alpha-minimal-20260426T153103Z.iso
RESOLUTION ?= 1920x1080
.PHONY: kernel loader disk grub gentoo run run-gentoo test-gentoo
kernel:
	sh scripts/build-linux73-uefi.sh
loader:
	$(MAKE) -C linux73/uefi
disk: kernel loader
	python3 scripts/make-linux73-uefi-disk.py
grub:
	$(MAKE) -C ../kotl-grub
gentoo: kernel loader grub
	python3 scripts/make-gentoo-uefi.py "$(GENTOO_ISO)"
# Running a prepared image never invokes a compiler or rewrites the disk.
run:
	python3 scripts/run-linux.py --resolution $(RESOLUTION)
run-gentoo:
	python3 scripts/run-linux.py --gentoo --resolution $(RESOLUTION)
test-gentoo:
	python3 scripts/run-linux.py --gentoo --test --resolution $(RESOLUTION)
