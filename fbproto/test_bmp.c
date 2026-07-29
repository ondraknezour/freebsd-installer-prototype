/*
 * test_bmp.c — host-side harness: renders all prototype screens to BMPs.
 * cc -O2 -o test_bmp test_bmp.c render.c && ./test_bmp 1280 800
 * BSD-2-Clause.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "render.h"

static void w32f(FILE *f, uint32_t v)
{
	fputc(v & 0xff, f); fputc(v >> 8 & 0xff, f);
	fputc(v >> 16 & 0xff, f); fputc(v >> 24 & 0xff, f);
}
static void w16f(FILE *f, uint16_t v)
{
	fputc(v & 0xff, f); fputc(v >> 8 & 0xff, f);
}
static void save(surface *s, const char *out)
{
	FILE *f = fopen(out, "wb");
	int x, y, pad = (4 - (s->w * 3) % 4) % 4;
	uint32_t px;

	if (f == NULL) exit(1);
	fputc('B', f); fputc('M', f);
	w32f(f, 54 + (uint32_t)s->w * s->h * 3 + s->h * pad);
	w32f(f, 0); w32f(f, 54);
	w32f(f, 40); w32f(f, s->w); w32f(f, s->h); w16f(f, 1); w16f(f, 24);
	w32f(f, 0); w32f(f, 0); w32f(f, 2835); w32f(f, 2835); w32f(f, 0); w32f(f, 0);
	for (y = s->h - 1; y >= 0; y--) {
		for (x = 0; x < s->w; x++) {
			px = s->px[(size_t)y * s->stride + x];
			fputc(px & 0xff, f); fputc(px >> 8 & 0xff, f);
			fputc(px >> 16 & 0xff, f);
		}
		for (x = 0; x < pad; x++) fputc(0, f);
	}
	fclose(f);
	fprintf(stderr, "wrote %s\n", out);
}

int main(int argc, char **argv)
{
	int w = argc > 1 ? atoi(argv[1]) : 1280;
	int h = argc > 2 ? atoi(argv[2]) : 800;
	surface s;

	s.w = w; s.h = h; s.stride = w;
	s.px = calloc((size_t)w * h, 4);
	if (s.px == NULL) return 1;
	{
		static hwitem hw[3];
		static int chk[3] = { 1, 1, 0 };

		render_console_info(9, 2);
		snprintf(hw[0].name, sizeof(hw[0].name),
		    "Intel graphics (8086:5917)");
		snprintf(hw[0].detail, sizeof(hw[0].detail),
		    "i915kms — resolution switching, smooth rendering");
		hw[0].status = 2;
		snprintf(hw[1].name, sizeof(hw[1].name),
		    "Network device (10ec:c821)");
		snprintf(hw[1].detail, sizeof(hw[1].detail),
		    "rtw88/rtw89 driver + firmware (fwget)");
		hw[1].status = 1;
		snprintf(hw[2].name, sizeof(hw[2].name),
		    "Fingerprint reader (27c6:5395)");
		snprintf(hw[2].detail, sizeof(hw[2].detail),
		    "no driver matched");
		hw[2].status = 3;

		static locstate loc;
		loc.country = 0;
		loc_country_defaults(0, &loc.tz, &loc.lang, &loc.kmap);
		loc.tz_auto = loc.lang_auto = loc.kmap_auto = 1;
		loc.open = -1;
		snprintf(loc.clock, sizeof(loc.clock),
		    "Tue 2026-07-07 14:32:05 CEST");

		screen_welcome(&s, 0, 0);  save(&s, "shot-welcome.bmp");
		screen_location(&s, &loc, 0); save(&s, "shot-location.bmp");
		loc.open = 0; loc.open_idx = 2;
		screen_location(&s, &loc, 0); save(&s, "shot-location-dd.bmp");
		loc.open = -1;
		screen_hardware(&s, hw, 3, chk, 0,
		    "Already driving your hardware: em (network), "
		    "snd_hda (audio)");
		save(&s, "shot-hardware.bmp");
		screen_hardware(&s, NULL, 0, chk, 0,
		    "Identified automatically, drivers loaded: vtnet "
		    "(network), vtblk (storage), virtio_gpu (display)");
		save(&s, "shot-hardware-ok.bmp");
		{
			static netstate nt;
			snprintf(nt.host, sizeof(nt.host), "knezour-nb");
			nt.host_auto = 1;
			nt.nifs = 2;
			snprintf(nt.ifs[0].name, sizeof(nt.ifs[0].name), "em0");
			snprintf(nt.ifs[0].kind, sizeof(nt.ifs[0].kind),
			    "Ethernet");
			nt.ifs[0].link = 1;
			snprintf(nt.ifs[0].addr, sizeof(nt.ifs[0].addr),
			    "DHCP · 192.168.1.42/24");
			snprintf(nt.ifs[1].name, sizeof(nt.ifs[1].name),
			    "wlan0");
			snprintf(nt.ifs[1].kind, sizeof(nt.ifs[1].kind),
			    "Wi-Fi (RTL8821CE)");
			nt.ifs[1].link = 0;
			snprintf(nt.ifs[1].addr, sizeof(nt.ifs[1].addr),
			    "Not connected");
			screen_network(&s, &nt, 1);
			save(&s, "shot-network.bmp");

			static addrstate ad;
			snprintf(nt.ifs[0].ip4, sizeof(nt.ifs[0].ip4),
			    "192.168.1.87/24");
			snprintf(nt.gw4, sizeof(nt.gw4), "192.168.1.1");
			snprintf(nt.dns, sizeof(nt.dns), "192.168.1.1");
			ad.v6mode = 1;
			snprintf(ad.v6addr, sizeof(ad.v6addr),
			    "2001:db8:2:1::7/64");
			screen_addresses(&s, &ad, &nt, 5);
			save(&s, "shot-addresses.bmp");
		}
		screen_disk(&s, 0, 0, 1); save(&s, "shot-disk.bmp");
		{
			static compstate cp = { .lib32 = 1, .dev_open = 1,
			    .dev = { 1, 0, 0, 0 } };
			screen_components(&s, &cp, 2);
			save(&s, "shot-components.bmp");
		}
		{
			static svcstate sv = { .svc = { 1, 1, 0, 1 },
			    .hard_open = 1, .hard = { 0, 0, 0, 0, 0, 1,
			    0, 1, 0, 0, 0, 0 } };
			screen_services(&s, &sv, 4);
			save(&s, "shot-services.bmp");
		}
		{
			static acctstate ac;
			snprintf(ac.pw, sizeof(ac.pw), "tajneheslo");
			snprintf(ac.pw2, sizeof(ac.pw2), "tajneheslo");
			screen_accounts(&s, &ac, 1);
			save(&s, "shot-accounts.bmp");
			ac.user_open = 1;
			snprintf(ac.user, sizeof(ac.user), "ondra");
			snprintf(ac.pw2, sizeof(ac.pw2), "tajnehesl");
			screen_accounts(&s, &ac, 4);
			save(&s, "shot-accounts-user.bmp");
		}
		screen_summary(&s, 0, 1, "knezour-nb", 0, 1);
		save(&s, "shot-summary.bmp");
		screen_done(&s, "/tmp/installerconfig"); save(&s, "shot-done.bmp");
	}
	return 0;
}
