# Third-party material

This repository embeds the following material that is not ours. Each item
keeps its original license or trademark status, independent of the
BSD-2-Clause license covering our own code (see LICENSE).

## FreeBSD name and logo

The **FreeBSD** name and the FreeBSD logo (the "orb") are registered
trademarks of **The FreeBSD Foundation**.

- `freebsd-vt-install/logo.h` — the mark as alpha bitmaps, rasterized from
  the orb geometry (path data taken from Simple Icons' `freebsd.svg`; the
  path data is CC0, but that does not affect the Foundation's trademark
  rights in the mark itself).
- `bootsplash/*.png` — loader-menu logo and splash artwork derived from
  the same mark.
- The preview screenshots (`freebsd-vt-install/preview-*.png`) show the
  mark as rendered by the prototype.

The mark is used here solely to identify the FreeBSD operating system in
an installer prototype for it; no endorsement by or affiliation with The
FreeBSD Foundation is implied. Any further use or redistribution of the
mark is subject to the Foundation's trademark terms:
<https://freebsdfoundation.org/legal/trademark-usage-terms-and-conditions/>

## Terminus font

Terminus Font is Copyright (c) Dimitar Toshkov Zhekov, licensed under the
**SIL Open Font License 1.1** <https://openfontlicense.org>.

- `freebsd-vt-install/font8.h` — Terminus BSD Console 8×16, extracted from
  FreeBSD's `sys/dev/vt/font/vt_font_default.c` (that file is BSD-2-Clause
  in the FreeBSD tree; the glyphs derive from Terminus).
- `freebsd-vt-install/font32.h` — Terminus Bold 16×32, converted from
  FreeBSD's `share/vt/fonts/terminus-b32.hex` (SIL OFL 1.1).

## DejaVu Sans

- `freebsd-vt-install/dejavu.h` — glyphs rasterized at build time from
  DejaVu Sans. DejaVu fonts are based on Bitstream Vera fonts,
  Copyright (c) 2003 Bitstream, Inc., under the **Bitstream Vera license**;
  the DejaVu additions are in the public domain.
  <https://dejavu-fonts.github.io/License.html>
