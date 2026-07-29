# Implementation backlog — design doc → code

Source of truth: `freebsd-installer-design.html` (rev 8).

## Project stages

1. **Stage 1 — complete UI prototype** (milestones M1–M3 below, M5
   i18n hooks at least structurally). All screens incl. desktop
   selection; real probes; full installerconfig export/honor.
2. **Stage 2 — bootable media mockup.** Build script producing a
   minimal bootable FreeBSD installer image (amd64 output) embedding
   the prototype + boot splash, to verify rendering, fonts, and driver
   detection (incl. GPU/DRM) on real hardware. Script must run on both
   amd64 and aarch64 hosts (cross-capable).
   BIOS-boot support: set `vbe_max_resolution` alongside
   `efi_max_resolution` in the media's loader.conf — the BIOS loader's
   VBE support (FreeBSD 13+) yields vt_vbefb, same fbio+mmap contract
   as efifb. Installer falls back to dialog bsdinstall when fbio
   reports no linear fb / depth < 15; optional 16bpp path in blit()
   for old VBE cards.
3. **Stage 3 — real installer images.** Extend stage 2 to images that
   install a real minimal system (fetching dists/pkgbase from the
   network) for amd64 and aarch64. (= M4 below)

Later: boot-only/disc1/dvd1 image types, desktop-environment
installation (UI selection exists from stage 1), riscv64, mass
deployment / network install as specified.

Status of each specified element against `freebsd-vt-install/`, ordered by
milestone within stage 1:

## M1 — Reported bugs + interaction framework

- [x] Focus model: Tab cycles through ALL interactive elements including
      Back / Continue / skip links (unified ui_item ring, draw order =
      Tab order; mouse clicks move focus; default never lands on Back)
- [x] Hardware screen empty on arm64 VM: good-news card + "identified
      automatically, drivers loaded: vtnet (network), ..." line built
      from attached pciconf devices of everyday classes
- [x] Location screen: working inline dropdown selectors (country →
      prefills tz/language/keymap with "auto" badges; override pins the
      value and clears the badge); live clock, updates once a second
- [x] Primary button shadow: layered soft shadow (6 expanding rrects,
      accumulating alpha) on primary button + focused card only
- [ ] Widget kit per design language: radio, checkbox, dropdown, text
      field with cursor, badge — DONE; still missing: accordion with
      count, proportional partition bar as reusable widget, eye toggle
- [ ] Hardware screen: plural-correct status sentences via i18n API
      (currently English hardcoded); "Skip, use safe defaults" footer
      variant; text wrapping for long autolines
- [ ] Layout contract everywhere: 22px title + one-line explainer, 48px
      gutters, Back bottom-left, primary bottom-right, skip as plain text

## M2 — Screens to spec (flow order)

- [ ] 00 splash: fallback-only wait state; async startup probes at launch
- [ ] 01 welcome: escape hatches (Live system, Rescue shell), console-map
      footer, action-only layout, progress strip starts
- [ ] 02 location: one choice prefills tz/language/keymap with "auto"
      badges (override clears badge); live clock card; hardware-clock
      UTC/localtime row with NTP heuristic; installer-language warning
      when system locale has no catalog (Slovak case)
- [ ] 03 hardware: three devmatch-gap cases (ports kmods, fwget firmware,
      no-driver report); source+cost badges per card; plural-correct
      status sentences; primary button states the plan verbatim;
      "Skip, use safe defaults"
- [ ] 03b display: only after KMS opt-in; success banner; EDID monitor
      identity; mode grid; 10-s revert pattern; writes kern.vt.fb.default_mode
- [ ] 04 network interfaces: hostname prefill chain (DHCP opt 12 → PTR →
      hostid) with auto badge; interface cards with live link/lease;
      degrades to hostname-only with no NIC; DHCP harvest (DNS, domain,
      NTP for clock heuristic)
- [ ] 05 wi-fi scan: signal-sorted rows, security badges, inline password
      expansion (no modal), rescan, regdomain prefilled from location
- [ ] 06 addresses: per-interface IPv4/IPv6 independent (DHCP-SLAAC/
      static/off), live result shown inline, monospace address fields
- [ ] 07 disk setup: guided ZFS default card with proportional partition
      preview + GELI checkbox; UFS/manual quiet; disk identity incl.
      serial (diskinfo/CAM); "Change disk…"
- [ ] 07b zfs pool: only with >1 disk; layout tiles with live usable-
      capacity/failure math; impossible layouts visible-but-disabled;
      disk rows with serials; pool name/swap/4K options
- [ ] 07c manual partitioning: staged in-memory plan, proportional map,
      inline Edit/Delete/Add rows, Undo all, "Auto layout instead",
      nothing-written-yet sentence
- [x] 08 components: base locked visible, lib32, Development accordion
      with count; exports DISTRIBUTIONS line
- [ ] 08b install source: pkgbase vs distribution sets; media vs mirror
      split with per-item source and size; auto-probed fastest mirror,
      overridable; appears only when something is missing from media
- [ ] 09 desktop: logo tiles uniform treatment, console-only first-class,
      download size per choice
- [ ] 10 accounts: root password + confirm ('*' masked, mismatch and
      required-password guards block Continue) and optional user via
      "Add a user account" button (wheel group, exported to
      installerconfig) — DONE; still missing: eye/reveal toggle,
      SSH-for-root checkbox (default off), hostname moves to network
      screen when that screen exists
- [x] 12 services: sshd/ntpd/powerd/dumpdev cards; hardening accordion
      "N of 12" (two-column rows); exports sysrc + sysctl.conf lines
- [ ] 13 summary: every decision one row, row-jump editing; single red
      warning w/ full disk identity + serial; "Erase X and install";
      "Save as install script…"; network-loaded banner in review mode
- [ ] 14 installing: honest progress bar, file counts, ETA, task
      checklist with current step marker
- [ ] 15 done: mirrors welcome; Reboot now / Open shell first

## M3 — Scripted / zero-touch

- [ ] installerconfig export covers every answer (currently: disk mode,
      hostname, rootpw, hardcoded tz)
- [ ] Honor existing installerconfig: config discovery order (kenv →
      DHCP URL → MAC/serial/default templates); review mode (jump to
      summary) and auto mode (countdown card, pause on key, webhook/
      syslog reporting, self-timed reboot, hostname-headline done screen)

## M4 — Real actions (beyond prototype)

- [ ] Execute the plan: gpart/zpool per staged layout, pkgbase / dist
      sets, desktop pkg install + rc wiring, rc.conf/loader.conf writes,
      kld_list persistence — or delegate via bsdinstall script (decide)
- [ ] Milestone 2 from README: replace bsdinstall on the memstick image

## M5 — Internationalization

- [ ] .po → sorted C array build step (~100-line Python, replaces msgfmt)
- [ ] Plural-expression evaluator (~150 lines, recursive descent);
      Czech as forcing function; every countable string through the API
- [ ] Language list = font atlas coverage ∩ existing catalogs;
      installer-language fallback selector wired to 02

## Cross-cutting rules (check on every screen)

Palette: 8 colors only. Radii 8/4/3. Shadows only on selected card +
primary button. Icons only where they speed recognition. Progress strip
in every step header. Primary buttons name the actual action. One
question per screen. Everything keyboard-operable; mouse a bonus.
