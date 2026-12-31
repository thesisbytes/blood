#!/bin/sh
# Builds bloodos.bin and bloodos.iso with the Blood version pinned in BLOOD_VERSION.
set -eu
cd "$(dirname "$0")"
VER=${1:-$(cat BLOOD_VERSION)}
BLOOD="$HOME/.blood/toolchains/v$VER/blood"
[ -x "$BLOOD" ] || { echo "Blood $VER is not installed; run ./upgrade.sh $VER"; exit 1; }
OUT=build; rm -rf $OUT; mkdir -p $OUT/iso/boot/grub
export BLOOD_CPU=generic BLOOD_TOOLCHAIN=local
"$BLOOD" build --emit staticlib --rt-prefix kblood -o $OUT/kernel.a
CF="-O2 -ffreestanding -fno-builtin -fno-stack-protector -fPIE -mno-red-zone -mgeneral-regs-only -Wall -Wno-empty-body"
clang $CF -c clot.c -o $OUT/clot.o
clang -c boot.S -o $OUT/boot.o
# If a newer Blood wants another libc function, this link names it: add it to clot.c.
ld.lld --no-relax -T linker.ld $OUT/boot.o $OUT/clot.o $OUT/kernel.a -o $OUT/bloodos64.elf
objcopy -O binary $OUT/bloodos64.elf $OUT/bloodos.bin
cp $OUT/bloodos.bin $OUT/iso/boot/
MOD=""
if [ -n "${DISK:-}" ]; then cp "$DISK" $OUT/iso/boot/disk.img; MOD="  module /boot/disk.img"; fi
printf '%s\n' 'set timeout=2' 'insmod all_video' 'insmod multiboot' 'menuentry "BloodOS" {' \
  '  set gfxpayload=1920x1080x32,1280x800x32,1024x768x32,auto' '  multiboot /boot/bloodos.bin' "$MOD" '}' > $OUT/iso/boot/grub/grub.cfg
grub-mkrescue -o $OUT/bloodos.iso $OUT/iso >$OUT/grub.log 2>&1 || { cat $OUT/grub.log; exit 1; }
echo "built with Blood $VER: $(du -h $OUT/bloodos.bin | cut -f1) kernel, $(du -h $OUT/bloodos.iso | cut -f1) iso"
