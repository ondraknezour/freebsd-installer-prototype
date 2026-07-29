/*
 * main_freebsd.c — vt(4) framebuffer backend for the installer prototype.
 *
 * Milestone: multi-screen flow with keyboard + sysmouse input, live
 * hardware probing via pciconf, and installerconfig export.
 *
 * Run as root: ./freebsd-vt-install            (allocates a free vt, switches back on exit)
 * Mouse needs moused: service moused onestart
 *
 * BSD-2-Clause.
 */
#include <sys/types.h>
#include <sys/consio.h>
#include <sys/fbio.h>
#include <sys/mman.h>
#include <sys/mouse.h>

#include <dev/evdev/input.h>
#include <sys/select.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <sys/wait.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "render.h"

#define CFG_PATH "/tmp/installerconfig"

enum { SC_WELCOME, SC_LOC, SC_HW, SC_NET, SC_ADDR, SC_DISK, SC_COMP,
    SC_ACCT, SC_SVC, SC_SUM, SC_DONE, SC_N };

static int tty = -1, mfd = -1;
static int vtnum = -1, prev_vt = -1;
static uint8_t *fb = MAP_FAILED;
static size_t fblen;
static struct termios tio_saved;
static int tio_ok;
static surface scr;
static volatile sig_atomic_t want_redraw, want_exit, vt_away;
static volatile sig_atomic_t vt_back;   /* blits owed after reacquire */

/* installer state */
static int sc = SC_WELCOME;
static int focus;                       /* ring index on current screen */
static int dsel = 0, denc = 1;
static acctstate acst;
static netstate net;
static addrstate adst;
static compstate comp;
static svcstate svc = { .svc = { 1, 1, 0, 1 } };
static int sum_saved;                   /* summary: config exported */
static hwitem hw[4];
static int hwn, hwchk[4];
static char hwauto[192];                /* "already driving: ..." line */
static locstate loc;
static int fbw, fbh, fbstride, fbbpp;
static int mx, my, mbtn;
static int mouse_psize = 8;
static int mouse_evdev;                 /* 1: /dev/input/eventN protocol */
static int abs_min_x, abs_max_x = 32767, abs_min_y, abs_max_y = 32767;

/* ------------- console teardown ------------- */
static void
restore(void)
{
	struct vt_mode vm;

	if (tty >= 0) {
		ioctl(tty, KDSETMODE, KD_TEXT);
		memset(&vm, 0, sizeof(vm));
		vm.mode = VT_AUTO;
		ioctl(tty, VT_SETMODE, &vm);
		if (tio_ok)
			tcsetattr(tty, TCSANOW, &tio_saved);
		if (prev_vt > 0)
			ioctl(tty, VT_ACTIVATE, prev_vt);
	}
	if (fb != MAP_FAILED)
		munmap(fb, fblen);
}

static void on_fatal(int sig) { restore(); signal(sig, SIG_DFL); raise(sig); }
static void on_term(int sig) { (void)sig; want_exit = 1; }
static void on_vt_release(int sig)
{
	(void)sig; vt_away = 1; ioctl(tty, VT_RELDISP, VT_TRUE);
}
static void on_vt_acquire(int sig)
{
	(void)sig;
	ioctl(tty, VT_RELDISP, VT_ACKACQ);
	vt_away = 0;
	/* one blit can race the console switch and lose — keep
	 * repainting for ~1 s so the last write is ours */
	vt_back = 10;
	want_redraw = 1;
}

/* ------------- frame out ------------- */
static void
blit(void)
{
	int x, y, w;
	uint32_t px;
	uint8_t *row;

	if (vt_away)
		return;
	w = scr.w < fbw ? scr.w : fbw;
	for (y = 0; y < scr.h && y < fbh; y++) {
		if (fbbpp == 4) {
			memcpy(fb + (size_t)y * fbstride,
			    scr.px + (size_t)y * scr.stride, (size_t)w * 4);
		} else {
			row = fb + (size_t)y * fbstride;
			for (x = 0; x < w; x++) {
				px = scr.px[(size_t)y * scr.stride + x];
				row[x * 3 + 0] = px & 0xff;
				row[x * 3 + 1] = px >> 8 & 0xff;
				row[x * 3 + 2] = px >> 16 & 0xff;
			}
		}
	}
}

/* software cursor, drawn straight to the framebuffer after each blit */
static const char *cursor_img[] = {
	"#           ", "##          ", "#o#         ", "#oo#        ",
	"#ooo#       ", "#oooo#      ", "#ooooo#     ", "#oooooo#    ",
	"#ooooooo#   ", "#oooooooo#  ", "#ooooo##### ", "#oo#oo#     ",
	"#o# #oo#    ", "##  #oo#    ", "#    #oo#   ", "     #oo#   ",
	"      ##    ",
};

static void
put_fb(int x, int y, uint32_t rgb)
{
	uint8_t *p;

	if (x < 0 || x >= fbw || y < 0 || y >= fbh)
		return;
	p = fb + (size_t)y * fbstride + (size_t)x * fbbpp;
	p[0] = rgb & 0xff; p[1] = rgb >> 8 & 0xff; p[2] = rgb >> 16 & 0xff;
	if (fbbpp == 4)
		p[3] = 0;
}

static void
draw_cursor(void)
{
	int r, c;
	const char *row;

	if (mfd < 0 || vt_away)
		return;
	for (r = 0; cursor_img[r] != NULL && r < 17; r++) {
		row = cursor_img[r];
		for (c = 0; row[c] != '\0'; c++) {
			if (row[c] == '#')
				put_fb(mx + c, my + r, 0x26221e);
			else if (row[c] == 'o')
				put_fb(mx + c, my + r, 0xf7f6f2);
		}
	}
}

/* ------------- hardware probe ------------- */
static const char *
pci_class_word(unsigned cls)
{
	switch (cls) {
	case 0x01: return "storage";
	case 0x02: return "network";
	case 0x03: return "display";
	case 0x04: return "audio";
	default:   return NULL;
	}
}

static void
probe_hw(void)
{
	FILE *p;
	char line[256], *at;
	char drv[32];
	const char *word;
	unsigned cls = 0, chip = 0, vend, dev;
	int attached;
	size_t alen = 0, i;

	hwn = 0;
	hwauto[0] = '\0';
	p = popen("pciconf -l 2>/dev/null", "r");
	if (p == NULL)
		return;
	while (fgets(line, sizeof(line), p) != NULL && hwn < 4) {
		at = strstr(line, "class=0x");
		if (at != NULL) cls = strtoul(at + 8, NULL, 16) >> 16;
		at = strstr(line, "chip=0x");
		if (at != NULL) chip = strtoul(at + 7, NULL, 16);
		vend = chip & 0xffff;
		dev = chip >> 16;
		attached = strncmp(line, "none", 4) != 0;

		/* attached devices of everyday classes feed the good-news
		 * line: "driver (class), ..." with unit digits stripped */
		word = pci_class_word(cls);
		if (attached && word != NULL) {
			for (i = 0; i < sizeof(drv) - 1 && line[i] != '\0' &&
			    line[i] != '@'; i++)
				drv[i] = line[i];
			drv[i] = '\0';
			while (i > 0 && drv[i - 1] >= '0' && drv[i - 1] <= '9')
				drv[--i] = '\0';
			if (alen == 0)
				alen = (size_t)snprintf(hwauto, sizeof(hwauto),
				    "Identified automatically, drivers "
				    "loaded: %s (%s)", drv, word);
			else if (strstr(hwauto, drv) == NULL &&
			    alen < sizeof(hwauto) - 1)
				alen += (size_t)snprintf(hwauto + alen,
				    sizeof(hwauto) - alen, ", %s (%s)",
				    drv, word);
		}

		if (cls == 0x03 && !attached) {         /* display, no driver */
			if (vend == 0x8086) {
				snprintf(hw[hwn].name, sizeof(hw[0].name),
				    "Intel graphics (%04x:%04x)", vend, dev);
				snprintf(hw[hwn].detail, sizeof(hw[0].detail),
				    "i915kms — resolution switching, smooth rendering");
				hw[hwn].status = 2; hwchk[hwn] = 1; hwn++;
			} else if (vend == 0x1002) {
				snprintf(hw[hwn].name, sizeof(hw[0].name),
				    "AMD graphics (%04x:%04x)", vend, dev);
				snprintf(hw[hwn].detail, sizeof(hw[0].detail),
				    "amdgpu — resolution switching, smooth rendering");
				hw[hwn].status = 2; hwchk[hwn] = 1; hwn++;
			} else {
				snprintf(hw[hwn].name, sizeof(hw[0].name),
				    "Display adapter (%04x:%04x)", vend, dev);
				snprintf(hw[hwn].detail, sizeof(hw[0].detail),
				    "no KMS driver known — plain framebuffer");
				hw[hwn].status = 3; hwchk[hwn] = 0; hwn++;
			}
		} else if (cls == 0x02 && !attached) {  /* network, no driver */
			snprintf(hw[hwn].name, sizeof(hw[0].name),
			    "Network device (%04x:%04x)", vend, dev);
			if (vend == 0x10ec)
				snprintf(hw[hwn].detail, sizeof(hw[0].detail),
				    "rtw88/rtw89 driver + firmware (fwget)");
			else if (vend == 0x8086)
				snprintf(hw[hwn].detail, sizeof(hw[0].detail),
				    "iwlwifi driver + firmware (fwget)");
			else
				snprintf(hw[hwn].detail, sizeof(hw[0].detail),
				    "no driver matched");
			hw[hwn].status = (vend == 0x10ec || vend == 0x8086) ? 1 : 3;
			hwchk[hwn] = hw[hwn].status != 3;
			hwn++;
		}
	}
	pclose(p);
	/* hwn == 0 is fine: the screen renders the good-news card and
	 * hwauto carries the list of already-driven devices */
}

/* ------------- network probe ------------- */
static void
probe_net(void)
{
	FILE *p;
	char line[256], path[64], names[3][16];
	int i, n = 0;

	net.nifs = 0;
	net.sel = 0;

	p = popen("ifconfig -l ether 2>/dev/null", "r");
	if (p != NULL) {
		if (fgets(line, sizeof(line), p) != NULL) {
			char *tok = strtok(line, " \t\n");

			while (tok != NULL && n < 3) {
				snprintf(names[n], sizeof(names[0]), "%s",
				    tok);
				n++;
				tok = strtok(NULL, " \t\n");
			}
		}
		pclose(p);
	}

	for (i = 0; i < n; i++) {
		netif_t *nf = &net.ifs[net.nifs];
		char cmd[64], addr[64] = "";
		int up = 0, dhcp;

		snprintf(nf->name, sizeof(nf->name), "%s", names[i]);
		snprintf(nf->kind, sizeof(nf->kind),
		    strncmp(names[i], "wlan", 4) == 0 ? "Wi-Fi" : "Ethernet");
		snprintf(cmd, sizeof(cmd), "ifconfig %s 2>/dev/null",
		    names[i]);
		p = popen(cmd, "r");
		if (p == NULL)
			continue;
		while (fgets(line, sizeof(line), p) != NULL) {
			if (strstr(line, "status: active") != NULL ||
			    strstr(line, "status: associated") != NULL)
				up = 1;
			if (strncmp(line, "\tinet ", 6) == 0 &&
			    addr[0] == '\0')
				sscanf(line + 6, "%63s", addr);
			if (strncmp(line, "\tinet6 ", 7) == 0 &&
			    strncmp(line + 7, "fe80", 4) != 0 &&
			    nf->ip6[0] == '\0')
				sscanf(line + 7, "%63s", nf->ip6);
		}
		pclose(p);
		nf->link = up;
		snprintf(nf->ip4, sizeof(nf->ip4), "%s", addr);
		snprintf(path, sizeof(path), "/var/db/dhclient.leases.%s",
		    names[i]);
		dhcp = access(path, F_OK) == 0;
		if (addr[0] != '\0')
			snprintf(nf->addr, sizeof(nf->addr), "%s%s",
			    dhcp ? "DHCP · " : "", addr);
		else
			snprintf(nf->addr, sizeof(nf->addr), "%s",
			    up ? "Link up — no address yet" :
			    "Not connected");
		net.nifs++;
	}

	/* default IPv4 gateway + first nameserver for the live lines */
	p = popen("netstat -rn -f inet 2>/dev/null", "r");
	if (p != NULL) {
		while (fgets(line, sizeof(line), p) != NULL)
			if (strncmp(line, "default", 7) == 0) {
				sscanf(line + 7, " %47s", net.gw4);
				break;
			}
		pclose(p);
	}
	p = fopen("/etc/resolv.conf", "r");
	if (p != NULL) {
		while (fgets(line, sizeof(line), p) != NULL)
			if (strncmp(line, "nameserver", 10) == 0) {
				sscanf(line + 10, " %47s", net.dns);
				break;
			}
		fclose(p);
	}
}

static void
init_hostname(void)
{
	char hn[64] = "";

	if (gethostname(hn, sizeof(hn)) == 0)
		snprintf(net.host, sizeof(net.host), "%s", hn);
	if (net.host[0] == '\0') {
		unsigned long hid = 0;
		size_t len = sizeof(hid);

		sysctlbyname("kern.hostid", &hid, &len, NULL, 0);
		snprintf(net.host, sizeof(net.host), "freebsd-%04lx",
		    hid & 0xffff);
	}
	net.host_auto = 1;
}

/* ------------- config export ------------- */
static int
export_config(void)
{
	FILE *f;

	f = fopen(CFG_PATH, "w");
	if (f == NULL)
		return -1;
	fprintf(f, "# installerconfig — generated by freebsd-vt-install (prototype)\n");
	fprintf(f, "# replay with: bsdinstall script %s\n\n", CFG_PATH);
	if (dsel == 0) {
		fprintf(f, "export ZFSBOOT_DISKS=\"ada0\"\n");
		fprintf(f, "export ZFSBOOT_VDEV_TYPE=stripe\n");
		fprintf(f, "export ZFSBOOT_SWAP_SIZE=8g\n");
		fprintf(f, "export ZFSBOOT_GELI_ENCRYPTION=%d\n", denc);
	} else {
		fprintf(f, "PARTITIONS=ada0\n");
	}
	fprintf(f, "DISTRIBUTIONS=\"kernel.txz base.txz%s%s%s%s%s\"\n\n",
	    comp.lib32 ? " lib32.txz" : "",
	    comp.dev[0] ? " src.txz" : "",
	    comp.dev[1] ? " ports.txz" : "",
	    comp.dev[2] ? " base-dbg.txz kernel-dbg.txz" : "",
	    comp.dev[3] ? " tests.txz" : "");
	fprintf(f, "#!/bin/sh\n");
	fprintf(f, "sysrc hostname=\"%s\"\n", net.host);
	fprintf(f, "sysrc sshd_enable=%s ntpd_enable=%s powerd_enable=%s "
	    "dumpdev=%s\n",
	    svc.svc[0] ? "YES" : "NO", svc.svc[1] ? "YES" : "NO",
	    svc.svc[2] ? "YES" : "NO", svc.svc[3] ? "AUTO" : "NO");
	{
		/* hardening: sysctl.conf lines / rc knobs per option */
		static const char *hcmd[SVC_NHARD] = {
	"echo security.bsd.see_other_uids=0 >> /etc/sysctl.conf",
	"echo security.bsd.see_other_gids=0 >> /etc/sysctl.conf",
	"echo security.bsd.see_jail_proc=0 >> /etc/sysctl.conf",
	"echo security.bsd.unprivileged_read_msgbuf=0 >> /etc/sysctl.conf",
	"echo security.bsd.unprivileged_proc_debug=0 >> /etc/sysctl.conf",
	"echo kern.randompid=1 >> /etc/sysctl.conf",
	"echo security.bsd.stack_guard_page=1 >> /etc/sysctl.conf",
	"sysrc clear_tmp_enable=YES",
	"sysrc syslogd_flags=-ss",
	"sysrc sendmail_enable=NONE",
	"sed -i '' 's/unknown.*off.secure/unknown off insecure/' /etc/ttys",
	"echo kern.coredump=0 >> /etc/sysctl.conf",
		};
		int i;

		for (i = 0; i < SVC_NHARD; i++)
			if (svc.hard[i])
				fprintf(f, "%s\n", hcmd[i]);
	}
	if (net.nifs > 0) {
		const char *ifn = net.ifs[net.sel].name;

		if (adst.v4mode == 0)
			fprintf(f, "sysrc ifconfig_%s=DHCP\n", ifn);
		else if (adst.v4mode == 1 && adst.v4addr[0] != '\0') {
			fprintf(f, "sysrc ifconfig_%s=\"inet %s\"\n", ifn,
			    adst.v4addr);
			if (adst.v4gw[0] != '\0')
				fprintf(f, "sysrc defaultrouter=%s\n",
				    adst.v4gw);
		}
		if (adst.v6mode == 0)
			fprintf(f, "sysrc ifconfig_%s_ipv6=\"inet6 "
			    "accept_rtadv\"\n", ifn);
		else if (adst.v6mode == 1 && adst.v6addr[0] != '\0') {
			fprintf(f, "sysrc ifconfig_%s_ipv6=\"inet6 %s\"\n",
			    ifn, adst.v6addr);
			if (adst.v6gw[0] != '\0')
				fprintf(f, "sysrc ipv6_defaultrouter=%s\n",
				    adst.v6gw);
		}
	}
	if (acst.pw[0] != '\0')
		fprintf(f, "echo '%s' | pw usermod root -h 0\n", acst.pw);
	if (acst.user_open && acst.user[0] != '\0') {
		fprintf(f, "pw useradd -n '%s' -m -G wheel -s /bin/sh\n",
		    acst.user);
		if (acst.userpw[0] != '\0')
			fprintf(f, "echo '%s' | pw usermod '%s' -h 0\n",
			    acst.userpw, acst.user);
	}
	fprintf(f, "tzsetup %s\n", loc_option_name(1, loc.tz));
	fclose(f);
	return 0;
}

/* ------------- vt allocation ------------- */
static int
acquire_free_vt(void)
{
	char path[32];
	pid_t pid;
	int cfd, fd, status;

	cfd = open("/dev/ttyv0", O_RDWR);
	if (cfd < 0)
		err(1, "open /dev/ttyv0");
	if (ioctl(cfd, VT_OPENQRY, &vtnum) != 0 || vtnum <= 0)
		errx(1, "VT_OPENQRY: no free virtual terminal");
	if (ioctl(cfd, VT_GETACTIVE, &prev_vt) != 0)
		prev_vt = -1;
	close(cfd);

	pid = fork();
	if (pid < 0)
		err(1, "fork");
	if (pid > 0) {
		waitpid(pid, &status, 0);
		exit(WIFEXITED(status) ? WEXITSTATUS(status) : 1);
	}
	if (setsid() < 0)
		warn("setsid");

	snprintf(path, sizeof(path), "/dev/ttyv%d", vtnum - 1);
	fd = open(path, O_RDWR);
	if (fd < 0)
		err(1, "open %s", path);
	if (ioctl(fd, TIOCSCTTY, 0) != 0)
		warn("TIOCSCTTY");
	if (ioctl(fd, VT_ACTIVATE, vtnum) != 0)
		warn("VT_ACTIVATE");
	if (ioctl(fd, VT_WAITACTIVE, vtnum) != 0)
		warn("VT_WAITACTIVE");
	fprintf(stderr, "using %s\n", path);
	return (fd);
}

/* ------------- drawing + actions ------------- */
static void
update_clock(void)
{
	time_t t = time(NULL);
	struct tm tmv;

	localtime_r(&t, &tmv);
	strftime(loc.clock, sizeof(loc.clock), "%a %Y-%m-%d %H:%M:%S %Z",
	    &tmv);
}

static void
draw(void)
{
	switch (sc) {
	case SC_WELCOME: screen_welcome(&scr, 0, focus); break;
	case SC_LOC:     update_clock();
	                 screen_location(&scr, &loc, focus); break;
	case SC_HW:      screen_hardware(&scr, hw, hwn, hwchk, focus,
	                     hwauto); break;
	case SC_NET:     screen_network(&scr, &net, focus); break;
	case SC_ADDR:    screen_addresses(&scr, &adst, &net, focus); break;
	case SC_DISK:    screen_disk(&scr, dsel, focus, denc); break;
	case SC_COMP:    screen_components(&scr, &comp, focus); break;
	case SC_ACCT:    screen_accounts(&scr, &acst, focus); break;
	case SC_SVC:     screen_services(&scr, &svc, focus); break;
	case SC_SUM:     screen_summary(&scr, dsel, denc, net.host, focus,
	                     sum_saved); break;
	case SC_DONE:    screen_done(&scr, CFG_PATH); break;
	}
	want_redraw = 1;
}

static void
go(int dir)
{
	/* the accounts screen requires a confirmed root password and,
	 * when a user is being added, a confirmed user password */
	if (dir > 0 && sc == SC_ACCT &&
	    (acst.pw[0] == '\0' || strcmp(acst.pw, acst.pw2) != 0 ||
	     (acst.user_open && acst.user[0] != '\0' &&
	      strcmp(acst.userpw, acst.userpw2) != 0))) {
		acst.tried = 1;
		draw();
		return;
	}
	if (dir > 0 && sc == SC_SUM) {
		if (export_config() == 0)
			sc = SC_DONE;
	} else if (dir > 0 && sc < SC_SUM) {
		sc++;
		/* no interface — the addresses screen has no subject */
		if (sc == SC_ADDR && net.nifs == 0)
			sc++;
	} else if (dir < 0 && sc > SC_WELCOME && sc != SC_DONE) {
		sc--;
		if (sc == SC_ADDR && net.nifs == 0)
			sc--;
	} else if (dir < 0 && sc == SC_DONE) {
		sc = SC_SUM;
	}
	focus = 0;
	loc.open = -1;
	sum_saved = 0;
	draw();
	/* never land the default focus on Back */
	if (ui_focused_id() == HID_BACK && ui_count() > 1) {
		focus = (focus + 1) % ui_count();
		draw();
	}
}

static void
focus_move(int d)
{
	int n = ui_count();

	if (n > 0)
		focus = (focus + n + d) % n;
	draw();
}

/* apply a dropdown selection on the location screen */
static void
loc_select(int fld, int idx)
{
	int tz, lg, km;

	if (idx < 0 || idx >= loc_option_count(fld))
		return;
	switch (fld) {
	case 0:
		loc.country = idx;
		loc_country_defaults(idx, &tz, &lg, &km);
		if (loc.tz_auto)   loc.tz = tz;
		if (loc.lang_auto) loc.lang = lg;
		if (loc.kmap_auto) loc.kmap = km;
		break;
	case 1: loc.tz = idx;   loc.tz_auto = 0;   break;
	case 2: loc.lang = idx; loc.lang_auto = 0; break;
	case 3: loc.kmap = idx; loc.kmap_auto = 0; break;
	}
	loc.open = -1;
}

/* activate an element by id — shared by mouse clicks and Enter/Space */
static void
ui_activate(int id)
{
	int ix, was;

	/* an open dropdown closes on any interaction outside its rows;
	 * clicking the field that opened it just closes (toggle) */
	if (sc == SC_LOC && loc.open >= 0 &&
	    !(id >= HID_DD0 && id <= HID_DD7)) {
		was = loc.open;
		loc.open = -1;
		if (id == HID_NONE || id == HID_FLD0 + was) {
			draw();
			return;
		}
	}
	if (id == HID_NONE)
		return;
	if (id == HID_SKIP) {
		/* skipping network configuration skips its detail screen */
		if (sc == SC_NET) {
			sc = SC_ADDR;   /* go(1) advances past it */
			go(1);
			return;
		}
		go(1);
		return;
	}
	if (id == HID_CONT) { go(1); return; }
	if (id == HID_BACK) { go(-1); return; }

	ix = ui_index_of(id);
	if (ix >= 0)
		focus = ix;

	switch (sc) {
	case SC_LOC:
		if (loc.open >= 0 && id >= HID_DD0 && id <= HID_DD7) {
			loc_select(loc.open, id - HID_DD0);
		} else if (id >= HID_FLD0 && id <= HID_FLD3) {
			loc.open = id - HID_FLD0;
			loc.open_idx = loc.open == 0 ? loc.country :
			    loc.open == 1 ? loc.tz :
			    loc.open == 2 ? loc.lang : loc.kmap;
		}
		break;
	case SC_HW:
		if (id >= HID_HW0 && id <= HID_HW3 &&
		    (hw[id - HID_HW0].status == 1 ||
		     hw[id - HID_HW0].status == 2))
			hwchk[id - HID_HW0] = !hwchk[id - HID_HW0];
		break;
	case SC_DISK:
		if (id >= HID_OPT0 && id <= HID_OPT2)
			dsel = id - HID_OPT0;
		else if (id == HID_ENC)
			denc = !denc;
		break;
	case SC_NET:
		if (id >= HID_OPT0 && id <= HID_OPT2 &&
		    id - HID_OPT0 < net.nifs)
			net.sel = id - HID_OPT0;
		break;
	case SC_ADDR:
		if (id >= HID_OPT0 && id <= HID_OPT2)
			adst.v4mode = id - HID_OPT0;
		else if (id >= HID_OPT3 && id <= HID_OPT5)
			adst.v6mode = id - HID_OPT3;
		break;
	case SC_COMP:
		if (id == HID_OPT0)
			comp.lib32 = !comp.lib32;
		else if (id == HID_ACC)
			comp.dev_open = !comp.dev_open;
		else if (id >= HID_DD0 && id <= HID_DD3)
			comp.dev[id - HID_DD0] = !comp.dev[id - HID_DD0];
		break;
	case SC_SVC:
		if (id >= HID_OPT0 && id <= HID_OPT3)
			svc.svc[id - HID_OPT0] = !svc.svc[id - HID_OPT0];
		else if (id == HID_ACC)
			svc.hard_open = !svc.hard_open;
		else if (id >= HID_DD0 && id <= HID_DD11)
			svc.hard[id - HID_DD0] = !svc.hard[id - HID_DD0];
		break;
	case SC_SUM:
		if (id == HID_SAVE && export_config() == 0)
			sum_saved = 1;
		break;
	case SC_ACCT:
		if (id == HID_ADDUSER) {
			acst.user_open = !acst.user_open;
			if (!acst.user_open) {
				acst.user[0] = '\0';
				acst.userpw[0] = '\0';
				acst.userpw2[0] = '\0';
			}
		}
		break;
	}
	draw();
}

static void
edit_key(char c)
{
	int id = ui_focused_id();
	char *buf;
	size_t n, max;

	if (sc == SC_NET && id == HID_FLD0) {
		buf = net.host;
		max = sizeof(net.host) - 1;
		net.host_auto = 0;      /* first keystroke pins the value */
	}
	else if (sc == SC_ADDR && id == HID_FLD0) { buf = adst.v4addr; max = sizeof(adst.v4addr) - 1; }
	else if (sc == SC_ADDR && id == HID_FLD1) { buf = adst.v4gw;   max = sizeof(adst.v4gw) - 1; }
	else if (sc == SC_ADDR && id == HID_FLD2) { buf = adst.v6addr; max = sizeof(adst.v6addr) - 1; }
	else if (sc == SC_ADDR && id == HID_FLD3) { buf = adst.v6gw;   max = sizeof(adst.v6gw) - 1; }
	else if (id == HID_FLD1) { buf = acst.pw;     max = sizeof(acst.pw) - 1; }
	else if (id == HID_FLD2) { buf = acst.pw2;    max = sizeof(acst.pw2) - 1; }
	else if (id == HID_FLD3) { buf = acst.user;   max = sizeof(acst.user) - 1; }
	else if (id == HID_FLD4) { buf = acst.userpw; max = sizeof(acst.userpw) - 1; }
	else if (id == HID_FLD5) { buf = acst.userpw2; max = sizeof(acst.userpw2) - 1; }
	else return;
	n = strlen(buf);
	if (c == 8 || c == 127) {
		if (n > 0)
			buf[n - 1] = '\0';
	} else if (c >= 32 && c < 127 && n < max) {
		buf[n] = c;
		buf[n + 1] = '\0';
	}
	draw();
}

/* ------------- input ------------- */
static void
handle_key(char c)
{
	int id, n;

	if (c == 27) {
		char c2 = 0;

		if (read(tty, &c2, 1) != 1) {   /* bare Esc */
			if (sc == SC_LOC && loc.open >= 0) {
				loc.open = -1;
				draw();
			} else if (sc == SC_WELCOME) {
				want_exit = 1;
			} else {
				go(-1);
			}
			return;
		}
		if (c2 == '[' || c2 == 'O') {
			while (read(tty, &c2, 1) == 1 &&
			    !(c2 >= 0x40 && c2 <= 0x7e))
				;
			if (sc == SC_LOC && loc.open >= 0) {
				n = loc_option_count(loc.open);
				if (c2 == 'B' || c2 == 'C')
					loc.open_idx = (loc.open_idx + 1) % n;
				else if (c2 == 'A' || c2 == 'D')
					loc.open_idx = (loc.open_idx + n - 1) % n;
				draw();
				return;
			}
			if (c2 == 'B' || c2 == 'C')
				focus_move(1);
			else if (c2 == 'A' || c2 == 'D')
				focus_move(-1);
		}
		return;
	}
	if ((c >= 32 || c == 8 || c == 127) && c != '\t' &&
	    ((sc == SC_ACCT && ui_focused_id() >= HID_FLD1 &&
	      ui_focused_id() <= HID_FLD5) ||
	     (sc == SC_NET && ui_focused_id() == HID_FLD0) ||
	     (sc == SC_ADDR && ui_focused_id() >= HID_FLD0 &&
	      ui_focused_id() <= HID_FLD3))) {
		edit_key(c);
		return;
	}
	switch (c) {
	case 'q': case 3:
		want_exit = 1;
		break;
	case '\t':
		/* Tab in an open dropdown selects the highlighted row,
		 * closes the list, and moves on — form-style behavior */
		if (sc == SC_LOC && loc.open >= 0)
			loc_select(loc.open, loc.open_idx);
		focus_move(1);
		break;
	case ' ':
		if (sc == SC_LOC && loc.open >= 0) {
			loc_select(loc.open, loc.open_idx);
			draw();
			break;
		}
		ui_activate(ui_focused_id());
		break;
	case '\r': case '\n':
		if (sc == SC_LOC && loc.open >= 0) {
			loc_select(loc.open, loc.open_idx);
			draw();
			break;
		}
		id = ui_focused_id();
		if (id == HID_BACK) {
			go(-1);
		} else if (sc == SC_LOC && id >= HID_FLD0 && id <= HID_FLD3) {
			ui_activate(id);        /* open the dropdown */
		} else if (id == HID_LIVE || id == HID_RESCUE ||
		    id == HID_ADDUSER || id == HID_SAVE || id == HID_SKIP ||
		    id == HID_ACC) {
			ui_activate(id);
		} else {
			go(1);                  /* default action */
		}
		break;
	case 'b': case 8: case 127:
		go(-1);
		break;
	case 'r':
		draw();
		break;
	}
}

static void
handle_mouse_evdev(void)
{
	struct input_event ev[16];
	ssize_t n;
	int i, clicked = 0, moved = 0;

	n = read(mfd, ev, sizeof(ev));
	if (n < (ssize_t)sizeof(ev[0]))
		return;
	for (i = 0; i < (int)(n / sizeof(ev[0])); i++) {
		switch (ev[i].type) {
		case EV_ABS:
			if (ev[i].code == ABS_X)
				mx = (int)((long)(ev[i].value - abs_min_x) *
				    (fbw - 1) / (abs_max_x - abs_min_x));
			else if (ev[i].code == ABS_Y)
				my = (int)((long)(ev[i].value - abs_min_y) *
				    (fbh - 1) / (abs_max_y - abs_min_y));
			moved = 1;
			break;
		case EV_REL:
			if (ev[i].code == REL_X)
				mx += ev[i].value;
			else if (ev[i].code == REL_Y)
				my += ev[i].value;
			moved = 1;
			break;
		case EV_KEY:
			if (ev[i].code == BTN_LEFT ||
			    ev[i].code == BTN_TOUCH) {
				if (ev[i].value && !mbtn)
					clicked = 1;
				mbtn = ev[i].value;
			}
			break;
		}
	}
	if (mx < 0) mx = 0;
	if (my < 0) my = 0;
	if (mx >= fbw) mx = fbw - 1;
	if (my >= fbh) my = fbh - 1;
	if (clicked)
		ui_activate(hot_hit(mx, my));
	if (moved || clicked)
		want_redraw = 1;
}

static void
handle_mouse(void)
{
	if (mouse_evdev) {
		handle_mouse_evdev();
		return;
	}
	{
	static unsigned char buf[128];
	static int have;
	unsigned char *p;
	ssize_t n;
	int dx, dy, btn, moved = 0;

	n = read(mfd, buf + have, sizeof(buf) - have);
	if (n <= 0)
		return;
	have += n;
	p = buf;
	while (have >= mouse_psize) {
		if ((p[0] & 0x80) == 0) {       /* resync */
			p++;
			have--;
			continue;
		}
		dx = (signed char)p[1] + (signed char)p[3];
		dy = (signed char)p[2] + (signed char)p[4];
		mx += dx;
		my -= dy;
		if (mx < 0) mx = 0;
		if (my < 0) my = 0;
		if (mx >= fbw) mx = fbw - 1;
		if (my >= fbh) my = fbh - 1;
		btn = !(p[0] & 0x04);           /* left, active low */
		if (btn && !mbtn)
			ui_activate(hot_hit(mx, my));
		mbtn = btn;
		moved = 1;
		p += mouse_psize;
		have -= mouse_psize;
	}
	memmove(buf, p, have);
	if (moved)
		want_redraw = 1;
	}
}

int
main(int argc, char **argv)
{
	struct fbtype ft;
	struct vt_mode vm;
	struct termios tio;
	fd_set rfds;
	struct timeval tv;
	u_int stride;
	int warm, level, maxfd;
	char c;

	if (argc > 1)
		tty = open(argv[1], O_RDWR);
	else
		tty = acquire_free_vt();
	if (tty < 0)
		err(1, "open vt");

	/* Register cleanup FIRST: acquire_free_vt() already switched the
	 * display to a fresh, blank vt. If any of the checks below fail
	 * (e.g. mmap refused on a virtio-gpu console), err() must run
	 * restore() to switch back — otherwise the user is left staring
	 * at a black vt while the message prints on the hidden one. */
	atexit(restore);
	signal(SIGINT, on_term);
	signal(SIGTERM, on_term);
	signal(SIGHUP, on_term);
	signal(SIGSEGV, on_fatal);
	signal(SIGBUS, on_fatal);

	if (ioctl(tty, FBIOGTYPE, &ft) != 0)
		err(1, "FBIOGTYPE (is this a vt console tty?)");
	if (ioctl(tty, FBIO_GETLINEWIDTH, &stride) != 0)
		err(1, "FBIO_GETLINEWIDTH");
	fbbpp = stride / ft.fb_width;
	if ((ft.fb_depth != 24 && ft.fb_depth != 32) ||
	    (fbbpp != 3 && fbbpp != 4))
		errx(1, "unsupported framebuffer: depth %d, %d bytes/px",
		    ft.fb_depth, fbbpp);
	fbw = ft.fb_width;
	fbh = ft.fb_height;
	fbstride = stride;
	fprintf(stderr, "framebuffer: %dx%d, depth %d, %d bytes/px\n",
	    fbw, fbh, ft.fb_depth, fbbpp);

	fblen = (size_t)fbstride * fbh;
	fb = mmap(NULL, fblen, PROT_READ | PROT_WRITE, MAP_SHARED, tty, 0);
	if (fb == MAP_FAILED) {
		/* The kernel refuses regardless of errno details:
		 * FreeBSD 15 reports EINVAL with the extended-error note
		 * "cdev driver does not support mmap"; older paths give
		 * ENXIO/ENODEV. All mean the same thing here: the console
		 * answered fbio ioctls but its vt driver has no mmap. */
		warn("mmap framebuffer");
		fprintf(stderr,
"\n"
"The console answers fbio ioctls but refuses mmap. That is the\n"
"signature of the virtio-gpu console driver (vt_vtgpu) used in\n"
"QEMU/KVM/UTM guests: its framebuffer only reaches the screen via\n"
"explicit guest-to-host flush commands, so the kernel disables mmap\n"
"on it (vd_fb_mmap = NULL). Rebuilding this program cannot help;\n"
"the kernel must hand the console to efifb instead. Set the VM\n"
"display device to standalone 'ramfb'. Hybrid virtio-ramfb is NOT\n"
"enough: QEMU treats its ramfb half as a boot-time fallback only,\n"
"so if the virtio-gpu half is left reset (vtgpu disabled), QEMU\n"
"shows 'display output is not active' even while efifb keeps\n"
"drawing into the perfectly good ramfb framebuffer.\n"
"Verify after boot:  dmesg | egrep 'efifb|vtgpu'\n");
		exit(1);
	}

	scr.w = fbw; scr.h = fbh; scr.stride = fbw;
	scr.px = calloc((size_t)scr.w * scr.h, 4);
	if (scr.px == NULL)
		err(1, "calloc");

	/* mouse (optional). Preference order:
	 * 1. FBPROTO_MOUSE=<path> override
	 * 2. evdev (/dev/input/eventN) — the modern HID stack (usbhid/hms);
	 *    this is where a Xen/QEMU USB tablet lands, with ABSOLUTE
	 *    coordinates that track the VNC pointer exactly
	 * 3. sysmouse (needs moused), then raw ums0/psm0 */
	{
		char path[32];
		const char *envp;
		struct input_absinfo ai;
		int ci;

		envp = getenv("FBPROTO_MOUSE");
		if (envp != NULL)
			mfd = open(envp, O_RDONLY | O_NONBLOCK);
		if (mfd >= 0 && strstr(envp, "input/event") != NULL)
			mouse_evdev = 1;
		/* scan all nodes; prefer ABSOLUTE axes (USB tablet that
		 * tracks the VNC pointer) over relative-only devices (often
		 * a phantom PS/2 psm0 that never speaks on a Xen guest) */
		{
			int best_fd = -1, best_abs = 0;
			char best_path[32] = "", best_name[64] = "";

			for (ci = 0; ci < 8; ci++) {
				struct input_absinfo tai;
				char name[64] = "?";
				int fd, has_abs, is_ptr;

				snprintf(path, sizeof(path),
				    "/dev/input/event%d", ci);
				fd = open(path, O_RDONLY | O_NONBLOCK);
				if (fd < 0)
					continue;
				ioctl(fd, EVIOCGNAME(sizeof(name)), name);
				/* EVIOCGBIT proved unreliable here; EVIOCGABS
				 * is proven — a real ABS_X range marks an
				 * absolute pointer. Name matching covers
				 * relative mice. */
				has_abs = ioctl(fd, EVIOCGABS(ABS_X),
				    &tai) == 0 && tai.maximum > tai.minimum;
				is_ptr = has_abs ||
				    strcasestr(name, "mouse") != NULL ||
				    strcasestr(name, "tablet") != NULL ||
				    strcasestr(name, "touch") != NULL;
				if (!is_ptr || strcasestr(name,
				    "keyboard") != NULL) {
					fprintf(stderr, "%s (%s): not a "
					    "pointer, skipping\n", path, name);
					close(fd);
					continue;
				}
				fprintf(stderr, "%s (%s): pointer, %s\n",
				    path, name,
				    has_abs ? "absolute" : "relative");
				if (best_fd < 0 || (has_abs && !best_abs)) {
					if (best_fd >= 0)
						close(best_fd);
					best_fd = fd;
					best_abs = has_abs;
					snprintf(best_path, sizeof(best_path),
					    "%s", path);
					snprintf(best_name, sizeof(best_name),
					    "%s", name);
				} else {
					close(fd);
				}
			}
			if (best_fd >= 0) {
				mfd = best_fd;
				mouse_evdev = 1;
				fprintf(stderr, "mouse: %s — %s (evdev%s)\n",
				    best_path, best_name,
				    best_abs ? ", absolute" : "");
			}
		}
		if (mfd >= 0 && mouse_evdev) {
			if (ioctl(mfd, EVIOCGABS(ABS_X), &ai) == 0 &&
			    ai.maximum > ai.minimum) {
				abs_min_x = ai.minimum;
				abs_max_x = ai.maximum;
			}
			if (ioctl(mfd, EVIOCGABS(ABS_Y), &ai) == 0 &&
			    ai.maximum > ai.minimum) {
				abs_min_y = ai.minimum;
				abs_max_y = ai.maximum;
			}
		}
		if (mfd < 0) {
			const char *cand[3] = {
				"/dev/sysmouse", "/dev/ums0", "/dev/psm0" };
			for (ci = 0; ci < 3 && mfd < 0; ci++) {
				mfd = open(cand[ci], O_RDONLY | O_NONBLOCK);
				if (mfd < 0)
					continue;
				level = 1;
				mouse_psize = 8;
				if (ioctl(mfd, MOUSE_SETLEVEL, &level) != 0)
					mouse_psize = 5;
				fprintf(stderr, "mouse: %s (%d-byte packets)\n",
				    cand[ci], mouse_psize);
			}
		}
	}
	if (mfd < 0)
		fprintf(stderr, "no mouse found\n");
	mx = fbw / 2; my = fbh / 2;

	probe_hw();
	probe_net();
	init_hostname();
	loc.country = 0;
	loc_country_defaults(0, &loc.tz, &loc.lang, &loc.kmap);
	loc.tz_auto = loc.lang_auto = loc.kmap_auto = 1;
	loc.open = -1;
	update_clock();
	render_console_info(vtnum, 2);
	{
		struct utsname un;
		char ver[40], *dash;

		if (uname(&un) == 0) {
			dash = strchr(un.release, '-');
			if (dash != NULL)
				*dash = '\0';
			snprintf(ver, sizeof(ver), "%s %s", un.sysname,
			    un.release);
			render_set_version(ver);
		}
	}

	if (tcgetattr(tty, &tio_saved) == 0) {
		tio_ok = 1;
		tio = tio_saved;
		cfmakeraw(&tio);
		tio.c_cc[VMIN] = 0;
		tio.c_cc[VTIME] = 1;
		tcsetattr(tty, TCSANOW, &tio);
	}

	signal(SIGUSR1, on_vt_release);
	signal(SIGUSR2, on_vt_acquire);
	memset(&vm, 0, sizeof(vm));
	vm.mode = VT_PROCESS;
	vm.relsig = SIGUSR1;
	vm.acqsig = SIGUSR2;
	vm.frsig = SIGINT;
	if (ioctl(tty, VT_SETMODE, &vm) != 0)
		warn("VT_SETMODE");

	if (ioctl(tty, KDSETMODE, KD_GRAPHICS) != 0)
		err(1, "KDSETMODE(KD_GRAPHICS)");
	tcflush(tty, TCIFLUSH);

	warm = 20;
	draw();

	{
	time_t last_tick = time(NULL);

	while (!want_exit) {
		/* live clock on the location screen, once a second */
		if (sc == SC_LOC && time(NULL) != last_tick) {
			last_tick = time(NULL);
			draw();
		}
		if (vt_back > 0) {
			vt_back--;
			want_redraw = 1;
		}
		if (want_redraw || warm > 0) {
			blit();
			draw_cursor();
			want_redraw = 0;
			if (warm > 0)
				warm--;
		}
		FD_ZERO(&rfds);
		FD_SET(tty, &rfds);
		maxfd = tty;
		if (mfd >= 0) {
			FD_SET(mfd, &rfds);
			if (mfd > maxfd)
				maxfd = mfd;
		}
		tv.tv_sec = 0;
		tv.tv_usec = 100000;
		if (select(maxfd + 1, &rfds, NULL, NULL, &tv) < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (FD_ISSET(tty, &rfds) && read(tty, &c, 1) == 1)
			handle_key(c);
		if (mfd >= 0 && FD_ISSET(mfd, &rfds))
			handle_mouse();
	}
	}
	return (0);
}
