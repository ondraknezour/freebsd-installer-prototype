# virtio_gpu mmap patch

Lets userland mmap the virtio-gpu console framebuffer — makes freebsd-vt-install
(and Xorg scfb) work in QEMU/KVM/UTM guests whose console is vtgpu.

## Why

The vtgpu driver's framebuffer is ordinary guest RAM, but the host only
repaints after explicit TRANSFER_TO_HOST_2D + RESOURCE_FLUSH commands,
which a userland process writing through mmap cannot send. The stock
driver therefore sets `vd_fb_mmap = NULL` and the kernel refuses mmap
("cdev driver does not support mmap").

This patch allows the mmap and, from the first mapped page onward, runs
a 10 Hz kernel timer that pushes the whole framebuffer to the host.
Crude but imperceptible for a UI that redraws per keypress. A mutex
serializes the control queue, since the timer now races console output.

## VM setup

UTM display: **virtio-ramfb** (the normal, working setup). Remove any
`hint.vtgpu.0.disabled` line from `/boot/loader.conf` — the whole point
is that vtgpu drives the console.

## Apply and build (in the VM, as root — pkgbase system)

The base system is pkg-managed, so: get sources from the matching
package, and install the patched kernel under its own name so the
pkg-owned `/boot/kernel` stays pristine and `pkg upgrade` keeps working.

    # sources exactly matching the installed kernel patch level
    pkg install -y FreeBSD-src
    # sanity: `freebsd-version -k` should match /usr/src (sys/conf/newvers.sh)

    cd /usr/src
    patch -p1 < /path/to/kernel-patch/virtio_gpu_mmap.patch

    make -j$(sysctl -n hw.ncpu) buildkernel
    make installkernel INSTKERNNAME=kernel.vtgpu

Then in `/boot/loader.conf`:

    kernel="kernel.vtgpu"
    kernels="kernel kernel.vtgpu"

`kernel=` makes the patched kernel the default; `kernels=` lists both in
the loader menu (option: cycle kernel), so the untouched pkg kernel
`/boot/kernel` is always one keystroke away if the patched one
misbehaves. Reboot.

After a `pkg upgrade` that brings a new FreeBSD-kernel/FreeBSD-src,
rebuild: reapply the patch if src was replaced, then buildkernel +
installkernel again (incremental, much faster than the first run).

The patch was generated against main and applies cleanly to 15.x; if
`patch` reports rejected hunks, note the .rej file contents.

## Test

    cd freebsd-vt-install && make clean && make && ./freebsd-vt-install

Expected: welcome screen renders; keypresses take effect within ~100 ms
(the flush tick). If it feels sluggish, lower the callout period in
`vtgpu_flush_callout_fn` (hz/10 → hz/25).

## Upstreaming

This fixes userland framebuffer access on every virtio-gpu console —
worth sending to FreeBSD. File a PR at https://bugs.freebsd.org
(Base System / kern) with the patch attached, referencing the
`vd_fb_mmap = NULL` limitation, or post to https://reviews.freebsd.org.
Likely reviewers: the driver's committers (see
`git log sys/dev/virtio/gpu/`). Possible upstream refinements they may
ask for: only flush while `KDSETMODE` is `KD_GRAPHICS`, stop the
callout when the last mapping goes away (needs object tracking), or a
dirty-region protocol instead of full-screen pushes.

The polished version of this patch is fault-driven dirty tracking, the
FreeBSD analog of Linux's `fb_deferred_io` (DisplayLink/SPI panels have
the same "host can't see CPU writes" problem): map the pages read-only,
catch the first write to each page as a page fault, batch the dirty
pages, flush only those, re-protect — idle screen costs nothing. Note
the current framebuffer pages are unmanaged device-pager pages, which
pmap doesn't dirty-track; this needs a managed VM object. A cheap
complementary path, since we control the installer: a driver ioctl
"flush this rectangle" called after each redraw — exact and event-
driven, but only helps clients that know about it (Xorg scfb doesn't).
