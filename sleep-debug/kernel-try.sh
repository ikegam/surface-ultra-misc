#!/bin/bash
# Boot another linux-omarchy build once, to find which build introduced a regression, without
# installing its package: unpack its modules next to the installed kernel, build a small
# initramfs for it and put both where the GRUB entry "PREVIOUS kernel (.old)" looks
# (/boot/n1x/vmlinuz.old, initrd.img.old; see the GRUB direct boot notes). No DKMS modules, no
# NVIDIA driver: a text console only.
#   sudo ./kernel-try.sh 7.3.6-1        # then reboot and pick "PREVIOUS kernel (.old)"
# Old builds are kept on the edge channel of pkgs.omarchy.org.
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
ver=${1:?version, e.g. 7.3.6-1}
d=/var/tmp/n1x-kernel-try; mkdir -p $d
pkg=$d/linux-omarchy-$ver-aarch64.pkg.tar.zst
[ -s "$pkg" ] || curl -fL --progress-bar -o "$pkg" "https://pkgs.omarchy.org/edge/aarch64/linux-omarchy-$ver-aarch64.pkg.tar.zst"
kver=$(bsdtar -tf "$pkg" | sed -n 's|^usr/lib/modules/\([^/]*\)/vmlinuz$|\1|p' | head -1)
[ -n "$kver" ] || { echo "no kernel in $pkg"; exit 1; }
[ "$kver" != "$(uname -r)" ] || { echo "$kver is the running kernel"; exit 1; }
if ! pacman -Qo /usr/lib/modules/$kver >/dev/null 2>&1; then
	rm -rf "/usr/lib/modules/$kver"
	bsdtar -xf "$pkg" -C / "usr/lib/modules/$kver"
	rm -f "/usr/lib/modules/$kver/pkgbase"     # not an installed kernel: keep the boot image hooks away
	depmod "$kver"
fi
cat > $d/mkinitcpio.conf <<'C'
MODULES=(i2c_mt65xx i2c_hid_acpi)
BINARIES=()
FILES=()
HOOKS=(base udev keyboard autodetect modconf keymap consolefont block encrypt filesystems fsck)
C
mkinitcpio -k "$kver" -c $d/mkinitcpio.conf -g /boot/n1x/initrd.img.old || true
[ -s /boot/n1x/initrd.img.old ] || { echo "no initramfs"; exit 1; }
cp "/usr/lib/modules/$kver/vmlinuz" /boot/n1x/vmlinuz.old
sync -f /boot/n1x
echo "OK: $kver is ready. Reboot and pick \"PREVIOUS kernel (.old)\" in GRUB."
