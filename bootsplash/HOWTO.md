# Static boot splash for the installer — how-to

## Reality check first

The classic kernel splash — splash(4), `splash_bmp.ko`, 256-color BMP in
loader.conf — is **syscons-only. vt(4) does not support it**, so on any
UEFI/vt system that whole mechanism is a dead end.

What we get instead, and it's enough: the **loader** (lua, FreeBSD 13+)
runs on the UEFI GOP framebuffer and can draw PNGs. So the graphical
boot experience is: loader with our artwork → `boot_mute` so the kernel
doesn't scribble dmesg over the screen → installer draws its first frame.

## Files in this directory

| File | Purpose |
|------|---------|
| `installer-logo-256.png` | Menu logo (replaces the orb), transparent background |
| `installer-brand.png` | Wordmark with sphere, transparent — brand replacement experiment |
| `installer-splash-1024.png` | Full-screen dark splash — matches loader's black letterbox |
| `installer-splash-1024-light.png` | Full-screen light splash — matches the installer canvas, for seam testing |

## Step 1 — custom logo in the loader menu

```sh
cp installer-logo-256.png /boot/images/
cp /boot/lua/gfx-orb.lua /boot/lua/gfx-installer.lua
# edit gfx-installer.lua: replace the referenced PNG path
# with /boot/images/installer-logo-256.png
# (exact variable name differs slightly across 13/14/15 —
#  look at what gfx-orb.lua sets and change just the filename)
```

Then in `/boot/loader.conf`:

```sh
loader_logo="installer"
autoboot_delay="3"
efi_max_resolution="1024x768"     # or your target mode
```

Optional decluttering of the menu while you're at it:
`loader_menu_frame="none"` drops the ASCII box.

## Step 2 — keep the kernel quiet

In `/boot/loader.conf`:

```sh
boot_mute="YES"
```

In `/etc/rc.conf`:

```sh
rc_startmsgs="NO"
```

`boot_mute` suppresses kernel console output; `rc_startmsgs` silences
the rc script chatter. Result: after the loader menu, the screen stays
visually quiet until the installer draws.

## Step 3 — test the seam (this is the actual experiment)

What we don't know until we try: whether vt clears the framebuffer to
its background color when it attaches, or leaves the loader's last
frame standing. Hence the two full-screen images:

1. Boot with `boot_mute` and watch what happens between the loader menu
   and the login prompt / installer start.
2. If the loader frame survives → we can draw
   `installer-splash-1024.png` **in the loader** (worth exploring the
   loader's gfx lua API further) and it stays up seamlessly.
3. If vt clears the screen → the gap is a blank console background.
   Then the best seam is: dark loader theme, and the installer's first
   act is painting its canvas — a sub-second dark→light cut, which
   looks intentional. The light splash variant lets you compare the
   opposite ordering.

For milestone 2 (hijacked memstick), the installer starts from
`/etc/rc.local`, so the quiet gap is only a couple of seconds of rc.

## Testing on the XCP-ng VM

All edits over ssh, then `reboot` and watch the XO console. Escape
hatches if something goes wrong: at the loader menu press `3` (escape
to prompt) and `unset boot_mute` + `boot`, or boot verbose from the
menu — boot_mute is a loader variable, not baked anywhere.

## Caveat

The gfx-*.lua internals are not a stable interface — filenames and
variable names have shifted between 13, 14, and 15. The pattern
(copy gfx-orb.lua, swap the PNG path, set `loader_logo`) is the
community-documented approach; always eyeball the copied file on the
version you're actually running.
