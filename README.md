# FreeBSD installer prototype

An experiment in what a friendlier FreeBSD installer could look like:
a graphical installer that renders directly on the vt(4) console
framebuffer — no Xorg, no Wayland, no ports, base system only.

![Welcome screen](freebsd-vt-install/preview-welcome.png)

## Design study

The project starts from a written design, not from code:
**[FreeBSD graphical installer — design study](https://ondraknezour.github.io/freebsd-installer-prototype/freebsd-installer-design.html)**
covers the reasoning behind every screen — what the current installer
gets wrong, what each screen should ask and in what order, and the
visual language the prototype implements. Read it first; the code is
the study made runnable. (Rendered via GitHub Pages; the source lives
at [`freebsd-installer-design.html`](freebsd-installer-design.html).)

## What's here

| Directory / file | What |
|------------------|------|
| [`freebsd-vt-install/`](freebsd-vt-install/) | The prototype itself: portable software renderer, vt(4) framebuffer backend, host-side BMP test harness. Build and run instructions in its [README](freebsd-vt-install/README.md). |
| [`bootsplash/`](bootsplash/) | Loader-menu logo and splash artwork, plus a [HOWTO](bootsplash/HOWTO.md) for a graphical boot path on vt(4) systems (where classic splash(4) doesn't work). |
| [`kernel-patch/`](kernel-patch/) | Kernel patch letting userland mmap the virtio-gpu console framebuffer, for running the prototype in QEMU/KVM/UTM guests. |
| [`freebsd-installer-design.html`](freebsd-installer-design.html) | The design study the prototype implements — [rendered version here](https://ondraknezour.github.io/freebsd-installer-prototype/freebsd-installer-design.html). |
| [`BACKLOG.md`](BACKLOG.md) | Status of each designed element against the code. |

## Status

Prototype / work in progress. Eleven screens (welcome → location →
hardware → network → addresses → disk → components → accounts →
services → summary → done) with keyboard and mouse input, live
hardware probing, and
export of a bsdinstall-compatible `installerconfig` script.

## License

BSD 2-Clause — see [LICENSE](LICENSE). Embedded fonts (Terminus, DejaVu
Sans) and the FreeBSD mark belong to their respective owners; the
FreeBSD name and logo are registered trademarks of The FreeBSD
Foundation. Details in [THIRD_PARTY.md](THIRD_PARTY.md). This is a
personal experiment, not affiliated with or endorsed by The FreeBSD
Foundation or the FreeBSD Project.
