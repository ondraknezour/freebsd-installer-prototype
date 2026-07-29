# freebsd-vt-install — FreeBSD installer prototype, milestone 1

Renders the installer's welcome screen directly on the vt(4) console
framebuffer. No Xorg, no Wayland, no ports — base system only.

## Files

| File | What |
|------|------|
| `render.c/.h` | Portable software renderer: rects, rounded rects (span method), circles, alpha blending, UTF-8 text in two base-system fonts. No OS dependencies. |
| `font8.h` | Terminus BSD Console 8×16 — extracted from `sys/dev/vt/font/vt_font_default.c` (the vt kernel default font, BSD-2-Clause). |
| `font32.h` | Terminus Bold 16×32 — from `share/vt/fonts/terminus-b32.hex` (SIL OFL 1.1). |
| `main_freebsd.c` | The vt backend: fbio query + mmap, `KD_GRAPHICS`, raw keyboard, `VT_PROCESS` switch handling, restore-on-any-exit. |
| `test_bmp.c` | Host-side harness: renders the same screen to a BMP on any OS. Verify rendering changes without booting anything. |

## Testing on XCP-ng 8.3

1. **Create the VM** (Xen Orchestra or XO Lite): template *FreeBSD* (or
   *Other install media*), 2 GB RAM, 20 GB disk, attach the official
   FreeBSD 15.0 **amd64 ISO**.
2. **Boot firmware: UEFI. Secure Boot: off.** This is the one setting
   that matters — UEFI gives the guest OVMF's GOP framebuffer, so vt(4)
   comes up as **efifb** with a 32-bit linear framebuffer. BIOS-mode HVM
   gives planar 640×480×16 VGA, which this prototype refuses.
   (FreeBSD's loader isn't Microsoft-signed, hence Secure Boot off.)
3. Install FreeBSD normally (this stock install is your dev box), enable
   sshd. The Xen PV drivers (xn0 network, xbd/ada disk) attach
   automatically from GENERIC.
4. Copy this directory over (`scp -r freebsd-vt-install vm:`), then in the VM:

       cd freebsd-vt-install && make

5. Run it **on the console**, not in the ssh session:
   - either log in on the VM console (XO's VNC view) and run `./freebsd-vt-install`,
   - or from ssh, target the console tty: `./freebsd-vt-install /dev/ttyv0`
     (run as root; the XO console shows the result).

   Keys on the console: `q`/`Esc` quit, `r` redraws. Alt+F2 switches
   away (the program releases the display), Alt+F1 back (it redraws) —
   the VT_PROCESS dance from the design doc, live.

6. **Resolution**: efifb inherits the GOP mode. To try other sizes, drop
   to the loader prompt and `gop set N` (list with `gop list`), or set
   `efi_max_resolution` in `loader.conf`.

## Troubleshooting

- `FBIOGTYPE: Inappropriate ioctl` — you ran it inside ssh/tmux without
  the tty argument, or the console is syscons. Use `./freebsd-vt-install /dev/ttyv0`.
- `unsupported framebuffer` / garbage colors — the VM booted BIOS mode.
  Switch the VM to UEFI firmware. Note that a *depth* of 24 is normal
  and fine: efifb reports color depth, while pixels are usually stored
  as 4-byte words — the program derives the real layout from the stride
  (and also handles genuinely packed 24-bit pixels).
- `mmap framebuffer: … cdev driver does not support mmap` (the exact
  wording is FreeBSD 15's extended-error note; the errno is EINVAL) —
  the console is driven by the virtio-gpu driver (QEMU/KVM/UTM guests;
  the default on UTM arm64). It forbids mmap because every screen
  update must be pushed to the host with explicit flush commands,
  which a foreign process writing through mmap can't send. Rebuilding
  freebsd-vt-install can't help — the kernel must hand the console to efifb: set
  the VM display device to standalone **ramfb** ("ram framebuffer
  standalone device"). The hybrid **virtio-ramfb** does *not* work
  with the hint: its ramfb half is a linear framebuffer and efifb
  attaches to it fine (`gop get` at the loader prompt shows a real
  address), but QEMU treats that half as a boot-time fallback only —
  with the virtio-gpu half reset and never re-initialized (that is
  what `hint.vtgpu.0.disabled="1"` does), QEMU shows "display output
  is not active" even while efifb draws into the framebuffer.
  Standalone ramfb has no virtio-gpu half, so its scanout is always
  displayed. Ramfb tops out at 1024×768; set
  `efi_max_resolution="1024x768"` in loader.conf (or `gop set` at
  the loader prompt each boot). Verify after boot:
  `dmesg | egrep 'efifb|vtgpu'`.
- Black screen after the mmap error (older builds) — freebsd-vt-install had
  switched to a fresh blank vt and exited before its restore handler
  was registered. Press Alt+F1, or from ssh:
  `vidcontrol -s 1 < /dev/ttyv0`. Fixed: cleanup is now registered
  before the framebuffer checks, so error messages land back on the
  console you started from.
- Black console after a crash — the program restores `KD_TEXT` via
  atexit and fatal-signal handlers, but if you SIGKILL it:
  `vidcontrol -s 1 < /dev/ttyv0` from ssh, or reboot the VM.

## Milestone status

Current build: proportional UI font (DejaVu Sans, embedded at build
time; Terminus kept as mono + licensing fallback), seven screens
(welcome → location → hardware → disk → accounts → summary → done),
mouse support via sysmouse (run `service moused onestart` first),
live PCI probe (`pciconf -l` parsed, unattached display/network
devices matched against a small driver table), editable text fields
on the accounts screen, and config export: the summary's
"Save config" writes a bsdinstall-compatible script to
`/tmp/installerconfig`.

Keys: Enter continue · Esc/B/Backspace back · Tab/arrows focus ·
Space select/toggle · type into focused fields on accounts · Q quit.
The welcome footer shows which console the installer occupies
(e.g. "console 9, Alt+F9") so users can find their way back from the
Alt+F2 log.

## Milestone 2 (when this works)

Take the official memstick image, `mdconfig` + mount it, copy `freebsd-vt-install`
in, and point `/etc/rc.local` (which normally execs bsdinstall) at it.
`dd` the image onto a VM disk, boot — your installer now owns the boot
path end to end.
