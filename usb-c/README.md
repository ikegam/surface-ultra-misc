# usb-c: USB-C port and charger info (UCSI)

(日本語: [README_jp.md](README_jp.md))

The USB-C PD controllers sit behind the EC. The EC exposes a UCSI 1.2 mailbox
as a HID device on SAM HID instance 7 (045E:0C97); Windows drives it with
SurfaceUcmUcsiHidClient.sys. With this installed:

- `/sys/class/typec/port0..2`: data/power role, partner, cable, PD revision
- `/sys/class/usb_power_delivery/pd*`: source and sink capabilities
- `/sys/class/power_supply/ucsi-source-psy-*`: the charger contract
  (e.g. 20 V / 4.5 A from a 90 W PD charger)

```
sudo ../ssam-helper/install.sh   # registers the SAM HID instance 7 node
sudo ./install.sh                # DKMS module surface_ucsi, loads it
```

`GET_CABLE_PROPERTY failed (-5)` once at load is harmless.

## Source

`surface_ucsi.c` (GPL-2.0) is from Force67's NixOS module
[github.com/Force67/surface-laptop-ultra](https://github.com/Force67/surface-laptop-ultra)
(`pkgs/surface-ucsi`), unchanged. `ucsi.h` is the kernel's
`drivers/usb/typec/ucsi/ucsi.h` from Linux 7.3.8 (not shipped in the
headers package). The SSAM node in `ssam-helper` follows their
`ssam-ucsi-node.patch`.
