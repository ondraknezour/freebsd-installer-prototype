/*
 * render.c — portable software renderer for the FreeBSD installer prototype.
 * BSD-2-Clause.
 */
#include <stdio.h>
#include <string.h>

#include "render.h"
#include "font8.h"      /* Terminus 8x16 — mono + licensing fallback */
#include "dejavu.h"     /* DejaVu Sans — primary UI face */
#include "logo.h"

/* ---------------- pixels ---------------- */
static inline void put(surface *s, int x, int y, uint32_t rgb)
{
	if ((unsigned)x < (unsigned)s->w && (unsigned)y < (unsigned)s->h)
		s->px[(size_t)y * s->stride + x] = rgb;
}

static inline void put_a(surface *s, int x, int y, uint32_t rgb, uint8_t a)
{
	uint32_t d, r, g, b;

	if ((unsigned)x >= (unsigned)s->w || (unsigned)y >= (unsigned)s->h)
		return;
	if (a == 0)
		return;
	if (a == 255) { s->px[(size_t)y * s->stride + x] = rgb; return; }
	d = s->px[(size_t)y * s->stride + x];
	r = (((rgb >> 16 & 0xff) * a) + ((d >> 16 & 0xff) * (255 - a))) / 255;
	g = (((rgb >>  8 & 0xff) * a) + ((d >>  8 & 0xff) * (255 - a))) / 255;
	b = (((rgb       & 0xff) * a) + ((d       & 0xff) * (255 - a))) / 255;
	s->px[(size_t)y * s->stride + x] = r << 16 | g << 8 | b;
}

void fill(surface *s, uint32_t rgb) { rect(s, 0, 0, s->w, s->h, rgb); }

void rect(surface *s, int x, int y, int w, int h, uint32_t rgb)
{
	int i, j;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			put(s, x + i, y + j, rgb);
}

void rect_a(surface *s, int x, int y, int w, int h, uint32_t rgb, uint8_t a)
{
	int i, j;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			put_a(s, x + i, y + j, rgb, a);
}

static int corner_inset(int r, int dy)
{
	int dx = 0;
	while (dx < r && (r - dx) * (r - dx) + (r - dy) * (r - dy) > r * r)
		dx++;
	return dx;
}

void rrect_a(surface *s, int x, int y, int w, int h, int r, uint32_t rgb, uint8_t a)
{
	int j, ins;

	if (r > w / 2) r = w / 2;
	if (r > h / 2) r = h / 2;
	for (j = 0; j < h; j++) {
		ins = 0;
		if (j < r) ins = corner_inset(r, j + 1);
		else if (j >= h - r) ins = corner_inset(r, h - j);
		if (a == 255)
			rect(s, x + ins, y + j, w - 2 * ins, 1, rgb);
		else
			rect_a(s, x + ins, y + j, w - 2 * ins, 1, rgb, a);
	}
}

void rrect(surface *s, int x, int y, int w, int h, int r, uint32_t rgb)
{
	rrect_a(s, x, y, w, h, r, rgb, 255);
}

void rrect_line(surface *s, int x, int y, int w, int h, int r, int t, uint32_t rgb)
{
	int j, ins, ins2;

	if (r > w / 2) r = w / 2;
	if (r > h / 2) r = h / 2;
	for (j = 0; j < h; j++) {
		ins = 0;
		if (j < r) ins = corner_inset(r, j + 1);
		else if (j >= h - r) ins = corner_inset(r, h - j);
		if (j < t || j >= h - t) {
			rect(s, x + ins, y + j, w - 2 * ins, 1, rgb);
			continue;
		}
		ins2 = 0;
		if (j < r) ins2 = corner_inset(r > t ? r - t : 1, j + 1 - t);
		else if (j >= h - r) ins2 = corner_inset(r > t ? r - t : 1, h - t - j);
		if (ins2 < ins) ins2 = ins;
		rect(s, x + ins, y + j, t + (ins2 - ins), 1, rgb);
		rect(s, x + w - ins - t - (ins2 - ins), y + j, t + (ins2 - ins), 1, rgb);
	}
}

void circle(surface *s, int cx, int cy, int r, uint32_t rgb)
{
	int x, y;
	for (y = -r; y <= r; y++)
		for (x = -r; x <= r; x++)
			if (x * x + y * y <= r * r)
				put(s, cx + x, cy + y, rgb);
}

void ring(surface *s, int cx, int cy, int r, int t, uint32_t rgb)
{
	int x, y, d, ri = r - t;
	for (y = -r; y <= r; y++)
		for (x = -r; x <= r; x++) {
			d = x * x + y * y;
			if (d <= r * r && d > ri * ri)
				put(s, cx + x, cy + y, rgb);
		}
}

static void alpha_blit(surface *s, int x, int y, const uint8_t *a,
    int w, int h, uint32_t rgb)
{
	int i, j;
	for (j = 0; j < h; j++)
		for (i = 0; i < w; i++)
			put_a(s, x + i, y + j, rgb, a[(size_t)j * w + i]);
}

/* ---------------- UTF-8 ---------------- */
static const char *u8_next(const char *p, uint32_t *cp)
{
	unsigned char c = (unsigned char)*p;

	if (c < 0x80) { *cp = c; return p + 1; }
	if ((c & 0xe0) == 0xc0) { *cp = (c & 0x1f) << 6 | (p[1] & 0x3f); return p + 2; }
	if ((c & 0xf0) == 0xe0) { *cp = (c & 0x0f) << 12 | (p[1] & 0x3f) << 6 | (p[2] & 0x3f); return p + 3; }
	*cp = (c & 0x07) << 18 | (p[1] & 0x3f) << 12 | (p[2] & 0x3f) << 6 | (p[3] & 0x3f);
	return p + 4;
}

/* ---------------- Terminus 8x16 (mono / fallback) ---------------- */
static const uint8_t *glyph8(uint32_t cp, int bold)
{
	int i;

	if (bold) {
		for (i = 0; i < FONT8_MAP_BOLD_N; i++)
			if (cp >= font8_map_bold[i].src &&
			    cp <= font8_map_bold[i].src + font8_map_bold[i].len)
				return &font8_bytes[(font8_map_bold[i].dst +
				    cp - font8_map_bold[i].src) * 16];
	}
	for (i = 0; i < FONT8_MAP_NORMAL_N; i++)
		if (cp >= font8_map_normal[i].src &&
		    cp <= font8_map_normal[i].src + font8_map_normal[i].len)
			return &font8_bytes[(font8_map_normal[i].dst +
			    cp - font8_map_normal[i].src) * 16];
	return NULL;
}

int text8(surface *s, int x, int y, const char *utf8, uint32_t rgb, int bold)
{
	uint32_t cp;
	const uint8_t *g;
	int row, col;

	while (*utf8) {
		utf8 = u8_next(utf8, &cp);
		g = glyph8(cp, bold);
		if (g == NULL)
			g = glyph8('?', 0);
		for (row = 0; row < 16; row++)
			for (col = 0; col < 8; col++)
				if (g[row] & (0x80 >> col))
					put(s, x + col, y + row, rgb);
		x += 8;
	}
	return x;
}

int text8_width(const char *utf8)
{
	uint32_t cp;
	int n = 0;
	while (*utf8) { utf8 = u8_next(utf8, &cp); n++; }
	return n * 8;
}

/* ---------------- DejaVu proportional ---------------- */
static const struct {
	const pglyph *g; const uint8_t *a; int n, lh;
} pf[4] = {
	{ pf_sm_g,  pf_sm_a,  PF_SM_N,  PF_SM_LH  },
	{ pf_md_g,  pf_md_a,  PF_MD_N,  PF_MD_LH  },
	{ pf_lg_g,  pf_lg_a,  PF_LG_N,  PF_LG_LH  },
	{ pf_smb_g, pf_smb_a, PF_SMB_N, PF_SMB_LH },
};

static const pglyph *pglyph_find(int f, uint32_t cp)
{
	int lo = 0, hi = pf[f].n - 1, mid;

	while (lo <= hi) {
		mid = (lo + hi) / 2;
		if (pf[f].g[mid].cp == cp)
			return &pf[f].g[mid];
		if (pf[f].g[mid].cp < cp)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return NULL;
}

int ptext(surface *s, int x, int y, int f, const char *utf8, uint32_t rgb)
{
	uint32_t cp;
	const pglyph *g;

	while (*utf8) {
		utf8 = u8_next(utf8, &cp);
		g = pglyph_find(f, cp);
		if (g == NULL)
			g = pglyph_find(f, '?');
		alpha_blit(s, x, y, &pf[f].a[g->off], g->w, pf[f].lh, rgb);
		x += g->w;
	}
	return x;
}

int ptext_w(int f, const char *utf8)
{
	uint32_t cp;
	const pglyph *g;
	int w = 0;

	while (*utf8) {
		utf8 = u8_next(utf8, &cp);
		g = pglyph_find(f, cp);
		if (g == NULL)
			g = pglyph_find(f, '?');
		w += g->w;
	}
	return w;
}

/* ---------------- unified focus ring + hotspots ---------------- */
#define HOT_MAX 32
static struct { int x, y, w, h, id; } hots[HOT_MAX];
static int nhots;
static int foc_cur, foc_n, foc_id_cur;

void ui_reset(int focus_index)
{
	nhots = 0;
	foc_cur = focus_index;
	foc_n = 0;
	foc_id_cur = HID_NONE;
}

static void hot_add(int x, int y, int w, int h, int id)
{
	if (nhots < HOT_MAX) {
		hots[nhots].x = x; hots[nhots].y = y;
		hots[nhots].w = w; hots[nhots].h = h;
		hots[nhots].id = id;
		nhots++;
	}
}

static int foc_ids[HOT_MAX];

int ui_item(int x, int y, int w, int h, int id)
{
	int focused = (foc_n == foc_cur);

	hot_add(x, y, w, h, id);
	if (focused)
		foc_id_cur = id;
	if (foc_n < HOT_MAX)
		foc_ids[foc_n] = id;
	foc_n++;
	return focused;
}

int ui_count(void) { return foc_n; }
int ui_focused_id(void) { return foc_id_cur; }

int ui_index_of(int id)
{
	int i;

	for (i = 0; i < foc_n && i < HOT_MAX; i++)
		if (foc_ids[i] == id)
			return i;
	return -1;
}

int hot_hit(int x, int y)
{
	int i;

	for (i = 0; i < nhots; i++)
		if (x >= hots[i].x && x < hots[i].x + hots[i].w &&
		    y >= hots[i].y && y < hots[i].y + hots[i].h)
			return hots[i].id;
	return HID_NONE;
}

/* ---------------- console info ---------------- */
static int ci_vt, ci_log;
static char os_ver[32] = "FreeBSD";

void render_set_version(const char *v)
{
	snprintf(os_ver, sizeof(os_ver), "%s", v);
}

void render_console_info(int installer_vt, int log_vt)
{
	ci_vt = installer_vt;
	ci_log = log_vt;
}

/* ---------------- shared chrome ---------------- */
/*
 * Soft shadow: layered rounded rects with low alpha, biased downward —
 * the cheap analog of the design doc's precomputed 1D blur kernel.
 * Starts below the top edge so the surface never gets a dark halo.
 * Drawn on exactly two surfaces: the focused/selected card and the
 * primary button.
 */
static void soft_shadow(surface *s, int x, int y, int w, int h, int r)
{
	static const uint8_t la[4] = { 14, 10, 6, 4 };
	int i;

	for (i = 3; i >= 0; i--)
		rrect_a(s, x - i - 1, y + 2, w + 2 * (i + 1), h + 1 + i,
		    r + i + 1, 0x6e2020, la[i]);
}

/*
 * Keyboard focus indicator for buttons: a red outline floating 3px
 * outside the element, canvas showing through the gap. Unmissable at
 * a glance, cheap to draw, and identical on every button.
 */
static void focus_ring(surface *s, int x, int y, int w, int h, int r)
{
	/* canvas-colored gap first, so the ring never sits on a shadow */
	rrect_line(s, x - 6, y - 6, w + 12, h + 12, r + 6, 4, C_CANVAS);
	rrect_line(s, x - 8, y - 8, w + 16, h + 16, r + 8, 2, C_RED);
}

static void header(surface *s, const char *label, int filled)
{
	int i;

	rect(s, 0, 0, s->w, 48, C_CARD);
	rect(s, 0, 48, s->w, 1, C_HAIR);
	alpha_blit(s, 32, 16, logo16_a, LOGO16_W, LOGO16_H, C_RED);
	ptext(s, 56, 14, F_SM, "FreeBSD installer", C_HDR);
	/* step label above the progress strip, right-aligned as one block */
	ptext(s, s->w - 32 - ptext_w(F_SM, label), 10, F_SM, label, C_MUT);
	for (i = 0; i < 9; i++)
		rect(s, s->w - 32 - 132 + i * 15, 32, 12, 4,
		    i < filled ? C_RED : C_SEG);
}

static void footer(surface *s, int cx, int y, const char *action,
    const char *skip)
{
	int bw, f, sw, sx;

	f = ui_item(cx + 48, y, 96, 40, HID_BACK);
	rrect(s, cx + 48, y, 96, 40, 8, C_CARD);
	rrect_line(s, cx + 48, y, 96, 40, 8, 1, C_SEG);
	ptext(s, cx + 48 + 18, y + 10, F_SM, "← Back", C_HDR);
	if (f)
		focus_ring(s, cx + 48, y, 96, 40, 8);

	bw = ptext_w(F_SMB, action) + 48;

	if (skip != NULL) {
		sw = ptext_w(F_SM, skip);
		sx = cx + 48 + 96 + (592 - 48 - 96 - bw - sw) / 2;
		f = ui_item(sx, y + 6, sw, 28, HID_SKIP);
		ptext(s, sx, y + 10, F_SM, skip, f ? C_RED : C_MUT);
		if (f)
			rect(s, sx, y + 32, sw, 2, C_RED);
	}

	f = ui_item(cx + 592 - bw, y, bw, 40, HID_CONT);
	soft_shadow(s, cx + 592 - bw, y, bw, 40, 8);
	rrect(s, cx + 592 - bw, y, bw, 40, 8, C_RED);
	ptext(s, cx + 592 - bw + 24, y + 10, F_SMB, action, 0xffffff);
	if (f)
		focus_ring(s, cx + 592 - bw, y, bw, 40, 8);
}

/* small "auto" style badge after a field label; returns new x */
static int badge(surface *s, int x, int y, const char *tx,
    uint32_t bg, uint32_t fg)
{
	int bw = ptext_w(F_SM, tx) + 14;

	rrect(s, x, y, bw, 20, 4, bg);
	ptext(s, x + 7, y + 1, F_SM, tx, fg);
	return x + bw;
}

static void field(surface *s, int x, int y, int w, const char *lab,
    const char *badge_tx, const char *val, int focus)
{
	if (focus) {
		soft_shadow(s, x, y, w, 56, 8);
		rrect(s, x, y, w, 56, 8, C_CARD);
		rrect_line(s, x, y, w, 56, 8, 2, C_RED);
	} else {
		rrect(s, x, y, w, 56, 8, C_CARD);
		rrect_line(s, x, y, w, 56, 8, 1, C_BORDER);
	}
	ptext(s, x + 16, y + 7, F_SM, lab, C_MUT);
	if (badge_tx != NULL)
		badge(s, x + 16 + ptext_w(F_SM, lab) + 8, y + 6, badge_tx,
		    0xf1efe8, 0x6e6a62);
	ptext(s, x + 16, y + 28, F_SM, val, C_TEXT);
}

/* ---------------- screens ---------------- */
void screen_welcome(surface *s, int pressed, int focus)
{
	int cx = (s->w - 640) / 2, cy = (s->h - 520) / 2;
	int x, y, bw, f, tw;
	char consoles[128];
	char title[64];

	snprintf(title, sizeof(title), "Welcome to %s", os_ver);
	static const char *sub = "A few questions and you'll be up and running.";
	static const char *btn = "Install FreeBSD  →";

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Welcome", 1);

	alpha_blit(s, cx + 320 - LOGO144_W / 2, cy + 40, logo144_a,
	    LOGO144_W, LOGO144_H, C_RED);
	x = cx + 320 - ptext_w(F_LG, title) / 2;
	ptext(s, x, cy + 200, F_LG, title, C_TEXT);
	x = cx + 320 - ptext_w(F_SM, sub) / 2;
	ptext(s, x, cy + 252, F_SM, sub, C_SEC);

	bw = ptext_w(F_SMB, btn) + 64;
	x = cx + 320 - bw / 2;
	y = cy + 300;
	f = ui_item(x, y, bw, 46, HID_CONT);
	if (!pressed)
		soft_shadow(s, x, y, bw, 46, 8);
	rrect(s, x, y + (pressed ? 2 : 0), bw, 46, 8, pressed ? 0x7c2222 : C_RED);
	ptext(s, x + 32, y + 12 + (pressed ? 2 : 0), F_SMB, btn, 0xffffff);
	if (f)
		focus_ring(s, x, y, bw, 46, 8);

	x = cx + 320 - ptext_w(F_SM, "▶ Live system    ·    Rescue shell") / 2;
	tw = ptext_w(F_SM, "▶ Live system");
	f = ui_item(x, cy + 372, tw, 24, HID_LIVE);
	x = ptext(s, x, cy + 376, F_SM, "▶ Live system", f ? C_RED : C_SEC);
	if (f)
		rect(s, x - tw, cy + 396, tw, 2, C_RED);
	x = ptext(s, x, cy + 376, F_SM, "    ·    ", C_MUT);
	tw = ptext_w(F_SM, "Rescue shell");
	f = ui_item(x, cy + 372, tw, 24, HID_RESCUE);
	ptext(s, x, cy + 376, F_SM, "Rescue shell", f ? C_RED : C_SEC);
	if (f)
		rect(s, x, cy + 396, tw, 2, C_RED);
	x += tw;

	if (ci_vt > 0)
		snprintf(consoles, sizeof(consoles),
		    "You are on console %d (Alt+F%d) — log runs on console %d "
		    "(Alt+F%d)", ci_vt, ci_vt, ci_log, ci_log);
	else
		snprintf(consoles, sizeof(consoles),
		    "Log on console 2 (Alt+F2)");
	x = cx + 320 - ptext_w(F_SM, consoles) / 2;
	ptext(s, x, cy + 410, F_SM, consoles, C_MUT);
}

/* ---- location option data ----
 * Prototype subset; the real installer generates the country list from
 * base zoneinfo/locale data. Language names limited to what the DejaVu
 * atlas covers. */
static const struct {
	const char *name;
	int tz, lang, kmap;             /* default option indices */
} loc_countries[] = {
	{ "Czechia",         0, 0, 0 },
	{ "Slovakia",        1, 1, 1 },
	{ "Germany",         2, 2, 2 },
	{ "Austria",         3, 2, 2 },
	{ "Poland",          4, 3, 3 },
	{ "United Kingdom",  5, 4, 4 },
	{ "United States",   6, 4, 5 },
};
static const char *loc_tzs[] = {
	"Europe/Prague", "Europe/Bratislava", "Europe/Berlin",
	"Europe/Vienna", "Europe/Warsaw", "Europe/London",
	"America/New_York",
};
static const char *loc_langs[] = {
	"Čeština", "Slovenčina", "Deutsch", "Polski", "English",
};
static const char *loc_kmaps[] = {
	"Czech (QWERTZ)", "Slovak (QWERTZ)", "German", "Polish",
	"UK", "US",
};

#define N(a) (int)(sizeof(a) / sizeof((a)[0]))

int loc_option_count(int field)
{
	switch (field) {
	case 0: return N(loc_countries);
	case 1: return N(loc_tzs);
	case 2: return N(loc_langs);
	default: return N(loc_kmaps);
	}
}

const char *loc_option_name(int field, int idx)
{
	if (idx < 0 || idx >= loc_option_count(field))
		return "?";
	switch (field) {
	case 0: return loc_countries[idx].name;
	case 1: return loc_tzs[idx];
	case 2: return loc_langs[idx];
	default: return loc_kmaps[idx];
	}
}

void loc_country_defaults(int country, int *tz, int *lang, int *kmap)
{
	if (country < 0 || country >= N(loc_countries))
		country = 0;
	*tz = loc_countries[country].tz;
	*lang = loc_countries[country].lang;
	*kmap = loc_countries[country].kmap;
}

/* open dropdown option list, drawn last so it overlays the screen */
static void dropdown(surface *s, int x, int y, int w, int field,
    int sel, int hi)
{
	int n = loc_option_count(field);
	int i, h = n * 34 + 8;

	soft_shadow(s, x, y, w, h, 8);
	rrect(s, x, y, w, h, 8, C_CARD);
	rrect_line(s, x, y, w, h, 8, 1, C_BORDER);
	for (i = 0; i < n; i++) {
		if (i == hi)
			rect(s, x + 4, y + 4 + i * 34, w - 8, 34, 0xf3e7e7);
		ptext(s, x + 16, y + 4 + i * 34 + 7, i == sel ? F_SMB : F_SM,
		    loc_option_name(field, i), i == hi ? C_TEXT : C_HDR);
		if (i == sel)
			ptext(s, x + w - 34, y + 4 + i * 34 + 7, F_SMB, "✓",
			    C_RED);
		hot_add(x, y + 4 + i * 34, w, 34, HID_DD0 + i);
	}
}

void screen_location(surface *s, const locstate *st, int focus)
{
	static const int fx[4] = { 48, 328, 48, 328 };
	static const int fy[4] = { 156, 156, 224, 224 };
	static const char *fl[4] = {
		"Location", "Time zone", "Language", "Keymap" };
	const int fsel[4] = { st->country, st->tz, st->lang, st->kmap };
	const int fauto[4] = { 0, st->tz_auto, st->lang_auto, st->kmap_auto };
	char val[64];
	int cx = (s->w - 640) / 2, cy = (s->h - 520) / 2;
	int i, f;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Location", 2);

	ptext(s, cx + 48, cy + 70, F_LG, "Where are you?", C_TEXT);
	ptext(s, cx + 48, cy + 118, F_SM,
	    "Pick your location — the rest is guessed. Fix anything wrong.",
	    C_SEC);

	for (i = 0; i < 4; i++) {
		f = ui_item(cx + fx[i], cy + fy[i], 264, 56, HID_FLD0 + i);
		snprintf(val, sizeof(val), "%s ▾",
		    loc_option_name(i, fsel[i]));
		field(s, cx + fx[i], cy + fy[i], 264, fl[i],
		    fauto[i] ? "auto" : NULL, val, f && st->open < 0);
	}

	rrect(s, cx + 48, cy + 296, 544, 46, 8, C_CARD);
	rrect_line(s, cx + 48, cy + 296, 544, 46, 8, 1, C_BORDER);
	ptext(s, cx + 66, cy + 309, F_SM, "Current time", C_SEC);
	ptext(s, cx + 592 - 18 - ptext_w(F_SM, st->clock),
	    cy + 309, F_SM, st->clock, C_TEXT);

	footer(s, cx, cy + 386, "Continue →", NULL);

	if (st->open >= 0 && st->open < 4)
		dropdown(s, cx + fx[st->open], cy + fy[st->open] + 60, 264,
		    st->open, fsel[st->open], st->open_idx);
}

void screen_hardware(surface *s, const hwitem *it, int n,
    const int *checked, int focus, const char *autoline)
{
	static const uint32_t badge_bg[4] =
	    { 0xe6ede2, 0xe6ede2, 0xf8ecd9, 0xf1efe8 };
	static const uint32_t badge_fg[4] =
	    { 0x3c5a2e, 0x3c5a2e, 0x7a5210, 0x6e6a62 };
	static const char *badge_tx[4] =
	    { "loaded", "on media", "download", "no driver" };
	char action[64];
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int i, y, bw, f, sel, nsel = 0;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Hardware", 3);

	ptext(s, cx + 48, cy + 60, F_LG, "Hardware drivers", C_TEXT);
	ptext(s, cx + 48, cy + 108, F_SM,
	    n > 0 ? "Optional drivers found for your hardware. Nothing is "
	    "written to disk yet." :
	    "Your hardware needs no extra drivers.", C_SEC);

	y = cy + 146;

	if (n == 0) {
		/* good news path: everything attached automatically */
		rrect(s, cx + 48, y, 544, 64, 8, C_CARD);
		rrect_line(s, cx + 48, y, 544, 64, 8, 1, C_BORDER);
		ptext(s, cx + 68, y + 10, F_MD, "✓", 0x3c5a2e);
		ptext(s, cx + 96, y + 8, F_SMB,
		    "All devices have drivers", C_TEXT);
		ptext(s, cx + 96, y + 32, F_SM,
		    "identified automatically, drivers already loaded",
		    C_SEC);
		y += 72;
	}

	for (i = 0; i < n && i < 4; i++) {
		sel = (it[i].status == 1 || it[i].status == 2);
		f = sel ? ui_item(cx + 48, y, 544, 64, HID_HW0 + i) : 0;
		if (f) {
			soft_shadow(s, cx + 48, y, 544, 64, 8);
			rrect(s, cx + 48, y, 544, 64, 8, C_CARD);
			rrect_line(s, cx + 48, y, 544, 64, 8, 2, C_RED);
		} else {
			rrect(s, cx + 48, y, 544, 64, 8, C_CARD);
			rrect_line(s, cx + 48, y, 544, 64, 8, 1,
			    it[i].status == 3 ? C_SEG : C_BORDER);
		}
		if (sel) {
			if (checked[i]) {
				rrect(s, cx + 68, y + 14, 16, 16, 3, C_RED);
				ptext(s, cx + 70, y + 12, F_SM, "✓", 0xffffff);
				nsel++;
			} else {
				rrect_line(s, cx + 68, y + 14, 16, 16, 3, 2,
				    0xc5c1b8);
			}
		} else if (it[i].status == 0) {
			ptext(s, cx + 68, y + 10, F_SM, "✓", 0x3c5a2e);
		} else if (it[i].status == 3) {
			ptext(s, cx + 68, y + 10, F_SM, "!", 0x7a5210);
		}
		ptext(s, cx + 96, y + 8, F_SMB, it[i].name,
		    it[i].status == 3 ? C_HDR : C_TEXT);
		ptext(s, cx + 96, y + 32, F_SM, it[i].detail, C_SEC);
		bw = ptext_w(F_SM, badge_tx[it[i].status]) + 18;
		rrect(s, cx + 592 - 16 - bw, y + 12, bw, 24, 4,
		    badge_bg[it[i].status]);
		ptext(s, cx + 592 - 16 - bw + 9, y + 15, F_SM,
		    badge_tx[it[i].status], badge_fg[it[i].status]);
		y += 72;
	}

	if (autoline != NULL && *autoline != '\0') {
		ptext(s, cx + 68, y + 6, F_SM, "✓", 0x3c5a2e);
		ptext(s, cx + 96, y + 6, F_SM, autoline, C_SEC);
		y += 40;
	}

	/* the primary button states the plan */
	if (nsel > 0)
		snprintf(action, sizeof(action),
		    nsel == 1 ? "Load %d driver and continue →" :
		    "Load %d drivers and continue →", nsel);
	else
		snprintf(action, sizeof(action), "Continue →");
	footer(s, cx, y + 16, action,
	    n > 0 ? "Skip, use safe defaults" : NULL);
}

void screen_network(surface *s, const netstate *st, int focus)
{
	char sub[96];
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int i, y, f, bw;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Network", 4);

	ptext(s, cx + 48, cy + 60, F_LG, "Network", C_TEXT);
	if (st->nifs == 0)
		snprintf(sub, sizeof(sub), "No usable network interface "
		    "found. Set the hostname — the rest can wait.");
	else if (st->nifs == 1)
		snprintf(sub, sizeof(sub), "One interface found. Confirm "
		    "or adjust it, or skip.");
	else
		snprintf(sub, sizeof(sub), "%d interfaces found. Pick one "
		    "to configure now, or skip.", st->nifs);
	ptext(s, cx + 48, cy + 104, F_SM, sub, C_SEC);

	f = ui_item(cx + 48, cy + 140, 340, 56, HID_FLD0);
	field(s, cx + 48, cy + 140, 340, "Hostname",
	    st->host_auto ? "auto" : NULL, *st->host ? st->host : " ", f);
	if (f)
		rect(s, cx + 48 + 16 + ptext_w(F_SM, st->host) + 2,
		    cy + 140 + 28, 2, 18, C_RED);

	y = cy + 216;
	for (i = 0; i < st->nifs && i < 3; i++) {
		f = ui_item(cx + 48, y, 544, 64, HID_OPT0 + i);
		if (f) {
			soft_shadow(s, cx + 48, y, 544, 64, 8);
			rrect(s, cx + 48, y, 544, 64, 8, C_CARD);
			rrect_line(s, cx + 48, y, 544, 64, 8, 2, C_RED);
		} else {
			rrect(s, cx + 48, y, 544, 64, 8, C_CARD);
			rrect_line(s, cx + 48, y, 544, 64, 8, 1, C_BORDER);
		}
		if (st->sel == i)
			ring(s, cx + 76, y + 31, 8, 5, C_RED);
		else
			ring(s, cx + 76, y + 31, 8, 2, 0xc5c1b8);
		{
			char nm[72];
			snprintf(nm, sizeof(nm), "%s — %s", st->ifs[i].name,
			    st->ifs[i].kind);
			ptext(s, cx + 96, y + 8, F_SMB, nm, C_TEXT);
		}
		ptext(s, cx + 96, y + 32, F_SM, st->ifs[i].addr, C_SEC);
		{
			const char *bt = st->ifs[i].link ? "Link up"
			    : "No link";
			bw = ptext_w(F_SM, bt) + 18;
			rrect(s, cx + 592 - 16 - bw, y + 12, bw, 24, 4,
			    st->ifs[i].link ? 0xe6ede2 : 0xf1efe8);
			ptext(s, cx + 592 - 16 - bw + 9, y + 15, F_SM, bt,
			    st->ifs[i].link ? 0x3c5a2e : 0x6e6a62);
		}
		y += 72;
	}

	footer(s, cx, y + 24, "Continue →",
	    st->nifs > 0 ? "Skip for now" : NULL);
}

/* label + monospace editable value (addresses read best aligned) */
static void mono_field(surface *s, int x, int y, int w, const char *lab,
    const char *val, const char *ph, int id)
{
	int f;

	f = ui_item(x, y, w, 56, id);
	if (f) {
		soft_shadow(s, x, y, w, 56, 8);
		rrect(s, x, y, w, 56, 8, C_CARD);
		rrect_line(s, x, y, w, 56, 8, 2, C_RED);
	} else {
		rrect(s, x, y, w, 56, 8, C_CARD);
		rrect_line(s, x, y, w, 56, 8, 1, C_BORDER);
	}
	ptext(s, x + 16, y + 7, F_SM, lab, C_MUT);
	if (*val == '\0' && ph != NULL) {
		text8(s, x + 16, y + 29, ph, 0xb3ada2, 0);
	} else {
		text8(s, x + 16, y + 29, val, C_TEXT, 0);
		if (f)
			rect(s, x + 16 + text8_width(val) + 2, y + 29, 2, 16,
			    C_RED);
	}
}

/* one horizontal radio option; returns nonzero when selected */
static void radio_opt(surface *s, int x, int y, const char *lab, int on,
    int id)
{
	int f;

	f = ui_item(x, y - 4, ptext_w(F_SM, lab) + 28, 28, id);
	if (on)
		ring(s, x + 9, y + 9, 8, 5, C_RED);
	else
		ring(s, x + 9, y + 9, 8, 2, 0xc5c1b8);
	ptext(s, x + 26, y, F_SM, lab, f ? C_TEXT : C_HDR);
	if (f)
		rect(s, x + 26, y + 22, ptext_w(F_SM, lab), 2, C_RED);
}

void screen_addresses(surface *s, const addrstate *st, const netstate *ns,
    int focus)
{
	static const char *v4labs[3] = { "DHCP", "Static", "Off" };
	static const char *v6labs[3] = { "SLAAC", "Static", "Off" };
	const netif_t *nf = &ns->ifs[ns->sel];
	char line[192], title[64];
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int y, h4, h6, i;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Network · Addresses", 4);

	snprintf(title, sizeof(title), "Addresses for %s", nf->name);
	ptext(s, cx + 48, cy + 60, F_LG, title, C_TEXT);
	ptext(s, cx + 48, cy + 104, F_SM,
	    "Both are optional, but at least one is needed to download "
	    "packages.", C_SEC);

	/* ---- IPv4 card ---- */
	y = cy + 140;
	h4 = st->v4mode == 1 ? 158 : 96;
	rrect(s, cx + 48, y, 544, h4, 8, C_CARD);
	rrect_line(s, cx + 48, y, 544, h4, 8, 1, C_BORDER);
	ptext(s, cx + 66, y + 12, F_SM, "IPv4", C_MUT);
	for (i = 0; i < 3; i++)
		radio_opt(s, cx + 66 + i * 110, y + 40, v4labs[i],
		    st->v4mode == i, HID_OPT0 + i);
	if (st->v4mode == 0) {
		if (nf->ip4[0] != '\0')
			snprintf(line, sizeof(line),
			    "✓ Lease %s · gw %s · DNS %s",
			    nf->ip4, ns->gw4[0] ? ns->gw4 : "—",
			    ns->dns[0] ? ns->dns : "—");
		else
			snprintf(line, sizeof(line),
			    "Waiting for a lease…");
		ptext(s, cx + 66, y + 70, F_SM, line,
		    nf->ip4[0] ? 0x3c5a2e : C_MUT);
	} else if (st->v4mode == 1) {
		mono_field(s, cx + 66, y + 66, 300, "Address / prefix",
		    st->v4addr, "192.168.1.10/24", HID_FLD0);
		mono_field(s, cx + 66 + 316, y + 66, 192, "Gateway",
		    st->v4gw, "192.168.1.1", HID_FLD1);
	} else {
		ptext(s, cx + 66, y + 70, F_SM, "IPv4 disabled on this "
		    "interface.", C_MUT);
	}

	/* ---- IPv6 card ---- */
	y += h4 + 14;
	h6 = st->v6mode == 1 ? 158 : 96;
	rrect(s, cx + 48, y, 544, h6, 8, C_CARD);
	rrect_line(s, cx + 48, y, 544, h6, 8, 1, C_BORDER);
	ptext(s, cx + 66, y + 12, F_SM, "IPv6", C_MUT);
	for (i = 0; i < 3; i++)
		radio_opt(s, cx + 66 + i * 110, y + 40, v6labs[i],
		    st->v6mode == i, HID_OPT3 + i);
	if (st->v6mode == 0) {
		if (nf->ip6[0] != '\0')
			snprintf(line, sizeof(line), "✓ %s", nf->ip6);
		else
			snprintf(line, sizeof(line),
			    "No global address yet — router advertisements "
			    "pending.");
		ptext(s, cx + 66, y + 70, F_SM, line,
		    nf->ip6[0] ? 0x3c5a2e : C_MUT);
	} else if (st->v6mode == 1) {
		mono_field(s, cx + 66, y + 66, 300, "Address / prefix",
		    st->v6addr, "2001:db8::7/64", HID_FLD2);
		mono_field(s, cx + 66 + 316, y + 66, 192, "Gateway",
		    st->v6gw, "fe80::1", HID_FLD3);
	} else {
		ptext(s, cx + 66, y + 70, F_SM, "IPv6 disabled on this "
		    "interface.", C_MUT);
	}

	footer(s, cx, y + h6 + 24, "Continue →", NULL);
}

/* small checkbox row (accordion items, option lists) */
static void chk_row(surface *s, int x, int y, int w, const char *lab,
    const char *note, int on, int id)
{
	int f;

	f = ui_item(x, y, w, 30, id);
	if (on) {
		rrect(s, x, y + 7, 15, 15, 3, C_RED);
		ptext(s, x + 2, y + 5, F_SM, "✓", 0xffffff);
	} else {
		rrect_line(s, x, y + 7, 15, 15, 3, 2,
		    f ? C_RED : 0xc5c1b8);
	}
	ptext(s, x + 26, y + 5, F_SM, lab, f ? C_TEXT : C_HDR);
	if (note != NULL)
		ptext(s, x + 26 + ptext_w(F_SM, lab) + 10, y + 5, F_SM,
		    note, C_MUT);
	if (f)
		rect(s, x + 26, y + 26, ptext_w(F_SM, lab), 2, C_RED);
}

/* accordion header card; returns its height (56) */
static void acc_header(surface *s, int x, int y, int w, const char *title,
    const char *sub, int nsel, int ntot, int open)
{
	char cnt[32];
	int f, bw;

	f = ui_item(x, y, w, 56, HID_ACC);
	if (f) {
		soft_shadow(s, x, y, w, 56, 8);
		rrect(s, x, y, w, 56, 8, C_CARD);
		rrect_line(s, x, y, w, 56, 8, 2, C_RED);
	} else {
		rrect(s, x, y, w, 56, 8, C_CARD);
		rrect_line(s, x, y, w, 56, 8, 1, C_BORDER);
	}
	ptext(s, x + 18, y + 8, F_SMB, title, C_HDR);
	ptext(s, x + 18, y + 30, F_SM, sub, C_MUT);
	snprintf(cnt, sizeof(cnt), "%d of %d %s", nsel, ntot,
	    open ? "▾" : "▶");
	bw = ptext_w(F_SM, cnt) + 24;
	rrect_line(s, x + w - 16 - bw, y + 13, bw, 30, 8, 1, C_SEG);
	ptext(s, x + w - 16 - bw + 12, y + 17, F_SM, cnt, C_HDR);
}

void screen_components(surface *s, const compstate *st, int focus)
{
	static const char *devlab[4] = {
		"System sources", "Ports tree", "Debug symbols",
		"Test suite" };
	static const char *devnote[4] = {
		"/usr/src", "/usr/ports", "base-dbg, kernel-dbg",
		"/usr/tests" };
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int y, i, f, nsel = 0;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Components", 6);

	ptext(s, cx + 48, cy + 60, F_LG, "Optional components", C_TEXT);
	ptext(s, cx + 48, cy + 104, F_SM,
	    "The base system is always installed.", C_SEC);

	/* base system — visible but locked */
	y = cy + 140;
	rrect(s, cx + 48, y, 544, 56, 8, C_CARD);
	rrect_line(s, cx + 48, y, 544, 56, 8, 1, C_BORDER);
	rrect(s, cx + 68, y + 20, 15, 15, 3, 0xc5c1b8);
	ptext(s, cx + 70, y + 18, F_SM, "✓", 0xffffff);
	ptext(s, cx + 96, y + 8, F_SM, "Base system", C_MUT);
	ptext(s, cx + 96, y + 30, F_SM, "Required", C_MUT);

	/* lib32 */
	y += 68;
	f = ui_item(cx + 48, y, 544, 56, HID_OPT0);
	if (f) {
		soft_shadow(s, cx + 48, y, 544, 56, 8);
		rrect(s, cx + 48, y, 544, 56, 8, C_CARD);
		rrect_line(s, cx + 48, y, 544, 56, 8, 2, C_RED);
	} else {
		rrect(s, cx + 48, y, 544, 56, 8, C_CARD);
		rrect_line(s, cx + 48, y, 544, 56, 8, 1, C_BORDER);
	}
	if (st->lib32) {
		rrect(s, cx + 68, y + 20, 15, 15, 3, C_RED);
		ptext(s, cx + 70, y + 18, F_SM, "✓", 0xffffff);
	} else {
		rrect_line(s, cx + 68, y + 20, 15, 15, 3, 2, 0xc5c1b8);
	}
	ptext(s, cx + 96, y + 8, F_SMB, "lib32", C_TEXT);
	ptext(s, cx + 96, y + 30, F_SM, "32-bit compatibility libraries",
	    C_SEC);

	/* development accordion */
	y += 68;
	for (i = 0; i < 4; i++)
		nsel += st->dev[i];
	acc_header(s, cx + 48, y, 544, "Development",
	    "Sources, ports, debugging", nsel, 4, st->dev_open);
	if (st->dev_open) {
		y += 56;
		rrect(s, cx + 48, y, 544, 4 * 30 + 16, 8, C_CARD);
		rrect_line(s, cx + 48, y, 544, 4 * 30 + 16, 8, 1, C_HAIR);
		for (i = 0; i < 4; i++)
			chk_row(s, cx + 88, y + 8 + i * 30, 464, devlab[i],
			    devnote[i], st->dev[i], HID_DD0 + i);
		y += 4 * 30 + 16;
	} else {
		y += 56;
	}

	footer(s, cx, y + 24, "Continue →", NULL);
}

const char *
svc_hard_label(int idx)
{
	static const char *labs[SVC_NHARD] = {
		"Hide other users' procs",
		"Hide other groups' procs",
		"Hide jail processes",
		"No msgbuf for unprivileged",
		"No debug for unprivileged",
		"Randomize process IDs",
		"Stack guard page",
		"Clean /tmp at boot",
		"No syslogd network socket",
		"Disable sendmail",
		"Single-user mode password",
		"Disable core dumps",
	};

	return (idx >= 0 && idx < SVC_NHARD) ? labs[idx] : "?";
}

void screen_services(surface *s, const svcstate *st, int focus)
{
	static const char *slab[4] = { "sshd", "ntpd", "powerd", "dumpdev" };
	static const char *ssub[4] = {
		"Remote access", "Time sync", "CPU power management",
		"Kernel crash dumps" };
	int cx = (s->w - 640) / 2, cy = (s->h - 620) / 2;
	int y, i, f, x, nsel = 0;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Services", 9);

	ptext(s, cx + 48, cy + 60, F_LG, "Services at boot", C_TEXT);
	ptext(s, cx + 48, cy + 104, F_SM,
	    "Start these automatically on the installed system.", C_SEC);

	y = cy + 140;
	for (i = 0; i < 4; i++) {
		x = cx + 48 + (i % 2) * 280;
		if (i == 2)
			y += 66;
		f = ui_item(x, y, 264, 56, HID_OPT0 + i);
		if (f) {
			soft_shadow(s, x, y, 264, 56, 8);
			rrect(s, x, y, 264, 56, 8, C_CARD);
			rrect_line(s, x, y, 264, 56, 8, 2, C_RED);
		} else {
			rrect(s, x, y, 264, 56, 8, C_CARD);
			rrect_line(s, x, y, 264, 56, 8, 1, C_BORDER);
		}
		if (st->svc[i]) {
			rrect(s, x + 18, y + 20, 15, 15, 3, C_RED);
			ptext(s, x + 20, y + 18, F_SM, "✓", 0xffffff);
		} else {
			rrect_line(s, x + 18, y + 20, 15, 15, 3, 2, 0xc5c1b8);
		}
		ptext(s, x + 46, y + 8, F_SMB, slab[i],
		    st->svc[i] ? C_TEXT : C_HDR);
		ptext(s, x + 46, y + 30, F_SM, ssub[i], C_SEC);
	}

	y += 80;
	for (i = 0; i < SVC_NHARD; i++)
		nsel += st->hard[i];
	acc_header(s, cx + 48, y, 544, "Security hardening",
	    "Hide processes, randomize PIDs, disable core dumps…",
	    nsel, SVC_NHARD, st->hard_open);
	y += 56;
	if (st->hard_open) {
		int rows = SVC_NHARD / 2;
		rrect(s, cx + 48, y, 544, rows * 30 + 16, 8, C_CARD);
		rrect_line(s, cx + 48, y, 544, rows * 30 + 16, 8, 1, C_HAIR);
		for (i = 0; i < SVC_NHARD; i++)
			chk_row(s, cx + 68 + (i % 2) * 272,
			    y + 8 + (i / 2) * 30, 256,
			    svc_hard_label(i), NULL, st->hard[i],
			    HID_DD0 + i);
		y += rows * 30 + 16;
	}

	footer(s, cx, y + 24, "Continue →", NULL);
}

void screen_disk(surface *s, int sel, int focus, int encrypt)
{
	static const char *names[3] = {
		"Guided — ZFS on root",
		"Guided — UFS",
		"Manual partitioning",
	};
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int i, y, h, bx0, bx1, f, fe;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Disk", 5);

	ptext(s, cx + 48, cy + 60, F_LG, "How should the disk be set up?",
	    C_TEXT);
	ptext(s, cx + 48, cy + 108, F_SM, "ada0 — Samsung SSD 870 EVO · "
	    "238 GB · serial S5Y1NG0N409762K", C_SEC);

	y = cy + 146;
	for (i = 0; i < 3; i++) {
		h = (i == 0 && sel == 0) ? 150 : 56;
		f = ui_item(cx + 48, y, 544, 56, HID_OPT0 + i);
		if (f) {
			soft_shadow(s, cx + 48, y, 544, h, 8);
			rrect(s, cx + 48, y, 544, h, 8, C_CARD);
			rrect_line(s, cx + 48, y, 544, h, 8, 2, C_RED);
		} else {
			rrect(s, cx + 48, y, 544, h, 8, C_CARD);
			rrect_line(s, cx + 48, y, 544, h, 8, 1, C_BORDER);
		}
		if (sel == i)
			ring(s, cx + 76, y + 27, 8, 5, C_RED);
		else
			ring(s, cx + 76, y + 27, 8, 2, 0xc5c1b8);
		ptext(s, cx + 96, y + 17, sel == i ? F_SMB : F_SM, names[i],
		    sel == i ? C_TEXT : C_HDR);
		if (i == 0 && sel == 0) {
			bx0 = cx + 96; bx1 = cx + 560;
			rect(s, bx0, y + 52, 38, 14, 0xc9a45c);
			rect(s, bx0 + 41, y + 52, 64, 14, 0x6d89a6);
			rect(s, bx0 + 108, y + 52, bx1 - bx0 - 108, 14, 0x7d9a6d);
			ptext(s, bx0, y + 72, F_SM,
			    "efi 260 MB · swap 8 GB · zroot 230 GB", C_MUT);
			fe = ui_item(bx0, y + 96, 240, 30, HID_ENC);
			if (encrypt) {
				rrect(s, bx0, y + 104, 16, 16, 3, C_RED);
				ptext(s, bx0 + 2, y + 102, F_SM, "✓", 0xffffff);
			} else {
				rrect_line(s, bx0, y + 104, 16, 16, 3, 2,
				    fe ? C_RED : 0xc5c1b8);
			}
			ptext(s, bx0 + 26, y + 102, F_SM,
			    "Encrypt disk (GELI)",
			    fe ? C_TEXT : C_HDR);
		}
		y += h + 12;
	}

	footer(s, cx, y + 10, "Continue →", NULL);
}

/* editable field with '*' masking and a text cursor when focused */
static void edit_field(surface *s, int x, int y, int w, const char *lab,
    const char *val, int mask, int focus, int id)
{
	char shown[40];
	size_t i, n;
	int f;

	if (mask) {
		n = strlen(val);
		if (n > sizeof(shown) - 1)
			n = sizeof(shown) - 1;
		for (i = 0; i < n; i++)
			shown[i] = '*';
		shown[n] = '\0';
		val = shown;
	}
	f = ui_item(x, y, w, 56, id);
	field(s, x, y, w, lab, NULL, *val ? val : " ", f);
	if (f)
		rect(s, x + 16 + ptext_w(F_SM, val) + 2, y + 28, 2, 18, C_RED);
	(void)focus;
}

void screen_accounts(surface *s, const acctstate *st, int focus)
{
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int f, y, mismatch, bw;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Accounts", 8);

	ptext(s, cx + 48, cy + 60, F_LG, "Set the root password", C_TEXT);
	ptext(s, cx + 48, cy + 104, F_SM,
	    "Type into the focused field. Root is the only account the "
	    "system needs.", C_SEC);

	edit_field(s, cx + 48, cy + 140, 264, "Root password", st->pw, 1,
	    focus, HID_FLD1);
	edit_field(s, cx + 328, cy + 140, 264, "Confirm password", st->pw2, 1,
	    focus, HID_FLD2);

	y = cy + 208;
	mismatch = st->pw2[0] != '\0' && strcmp(st->pw, st->pw2) != 0;
	if (mismatch) {
		ptext(s, cx + 48, y, F_SM, "The passwords do not match.",
		    C_RED);
		y += 26;
	} else if (st->tried && st->pw[0] == '\0') {
		ptext(s, cx + 48, y, F_SM,
		    "A root password is required to continue.", C_RED);
		y += 26;
	} else if (st->tried && strcmp(st->pw, st->pw2) != 0) {
		ptext(s, cx + 48, y, F_SM,
		    "Confirm the root password to continue.", C_RED);
		y += 26;
	}

	if (st->user_open) {
		edit_field(s, cx + 48, y + 8, 264, "Username", st->user, 0,
		    focus, HID_FLD3);
		edit_field(s, cx + 48, y + 76, 264, "User password",
		    st->userpw, 1, focus, HID_FLD4);
		edit_field(s, cx + 328, y + 76, 264, "Confirm password",
		    st->userpw2, 1, focus, HID_FLD5);
		if (st->userpw2[0] != '\0' &&
		    strcmp(st->userpw, st->userpw2) != 0) {
			ptext(s, cx + 48, y + 142, F_SM,
			    "The user passwords do not match.", C_RED);
		} else if (st->tried && st->user[0] != '\0' &&
		    strcmp(st->userpw, st->userpw2) != 0) {
			ptext(s, cx + 48, y + 142, F_SM,
			    "Confirm the user password to continue.", C_RED);
		} else {
			ptext(s, cx + 48, y + 142, F_SM,
			    "The user is created in the wheel group "
			    "(can use su).", C_MUT);
		}
		y += 172;
	} else {
		ptext(s, cx + 48, y + 8, F_SM,
		    "More accounts can be added any time later with "
		    "adduser(8).", C_MUT);
		y += 8;
	}

	/* secondary button: add / remove the optional user account */
	{
		const char *tx = st->user_open ? "- Remove user account"
		    : "+ Add a user account";
		bw = ptext_w(F_SM, tx) + 36;
		f = ui_item(cx + 48, y + 34, bw, 36, HID_ADDUSER);
		rrect(s, cx + 48, y + 34, bw, 36, 8, C_CARD);
		rrect_line(s, cx + 48, y + 34, bw, 36, 8, 1, C_SEG);
		ptext(s, cx + 48 + 18, y + 34 + 8, F_SM, tx, C_HDR);
		if (f)
			focus_ring(s, cx + 48, y + 34, bw, 36, 8);
	}

	footer(s, cx, y + 106, "Continue →", NULL);
}

void screen_summary(surface *s, int disk_sel, int enc, const char *host,
    int focus, int saved)
{
	static const char *disks[3] = {
		"ada0 — ZFS on root", "ada0 — UFS", "ada0 — manual layout" };
	char line[128];
	int cx = (s->w - 640) / 2, cy = (s->h - 560) / 2;
	int y;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(focus);
	fill(s, C_CANVAS);
	header(s, "Summary", 9);

	ptext(s, cx + 48, cy + 60, F_LG, "Ready to install", C_TEXT);
	ptext(s, cx + 48, cy + 108, F_SM,
	    "Review your choices, save them as a script, or start "
	    "installation.", C_SEC);

	y = cy + 146;
	rrect(s, cx + 48, y, 544, 158, 8, C_CARD);
	rrect_line(s, cx + 48, y, 544, 158, 8, 1, C_BORDER);
	snprintf(line, sizeof(line), "%s%s", disks[disk_sel],
	    enc && disk_sel == 0 ? ", GELI encrypted" : "");
	ptext(s, cx + 66, y + 14, F_SM, "Disk", C_MUT);
	ptext(s, cx + 240, y + 14, F_SM, line, C_TEXT);
	rect(s, cx + 66, y + 50, 508, 1, C_HAIR);
	ptext(s, cx + 66, y + 66, F_SM, "Hostname", C_MUT);
	ptext(s, cx + 240, y + 66, F_SM, *host ? host : "(not set)", C_TEXT);
	rect(s, cx + 66, y + 102, 508, 1, C_HAIR);
	ptext(s, cx + 66, y + 118, F_SM, "Location", C_MUT);
	ptext(s, cx + 240, y + 118, F_SM,
	    "Czechia · Europe/Prague · cs_CZ.UTF-8", C_TEXT);

	y += 174;
	rrect(s, cx + 48, y, 544, 52, 8, 0xf8e8e8);
	rrect_line(s, cx + 48, y, 544, 52, 8, 1, 0xd8a8a8);
	ptext(s, cx + 66, y + 15, F_SM,
	    "All data on ada0 (Samsung SSD 870 EVO, 238 GB) will be erased.",
	    0x7c2222);

	if (saved)
		ptext(s, cx + 48, y + 62, F_SM,
		    "Saved to /tmp/installerconfig — replay with "
		    "bsdinstall script.", 0x3c5a2e);

	/* three actions: Back · Save install script · Erase and install */
	{
		static const char *stx = "Save install script";
		static const char *itx = "Erase ada0 and install →";
		int fy = y + 90, f, sw, iw, sx;

		f = ui_item(cx + 48, fy, 84, 40, HID_BACK);
		rrect(s, cx + 48, fy, 84, 40, 8, C_CARD);
		rrect_line(s, cx + 48, fy, 84, 40, 8, 1, C_SEG);
		ptext(s, cx + 48 + 14, fy + 10, F_SM, "← Back", C_HDR);
		if (f)
			focus_ring(s, cx + 48, fy, 84, 40, 8);

		iw = ptext_w(F_SMB, itx) + 36;
		sw = ptext_w(F_SM, stx) + 28;
		sx = cx + 592 - iw - 10 - sw;

		f = ui_item(sx, fy, sw, 40, HID_SAVE);
		rrect(s, sx, fy, sw, 40, 8, C_CARD);
		rrect_line(s, sx, fy, sw, 40, 8, 1, C_SEG);
		ptext(s, sx + 14, fy + 10, F_SM, stx, C_HDR);
		if (f)
			focus_ring(s, sx, fy, sw, 40, 8);

		f = ui_item(cx + 592 - iw, fy, iw, 40, HID_CONT);
		soft_shadow(s, cx + 592 - iw, fy, iw, 40, 8);
		rrect(s, cx + 592 - iw, fy, iw, 40, 8, C_RED);
		ptext(s, cx + 592 - iw + 18, fy + 10, F_SMB, itx, 0xffffff);
		if (f)
			focus_ring(s, cx + 592 - iw, fy, iw, 40, 8);
	}
}

void screen_done(surface *s, const char *path)
{
	int cx = (s->w - 640) / 2, cy = (s->h - 400) / 2;
	int x;

	if (cx < 0) cx = 0;
	if (cy < 0) cy = 0;
	ui_reset(0);
	fill(s, C_CANVAS);
	header(s, "Done", 9);

	circle(s, cx + 320, cy + 90, 28, 0xe6ede2);
	ptext(s, cx + 320 - ptext_w(F_LG, "✓") / 2, cy + 70, F_LG, "✓",
	    0x3c5a2e);
	x = cx + 320 - ptext_w(F_LG, "Configuration exported") / 2;
	ptext(s, x, cy + 150, F_LG, "Configuration exported", C_TEXT);
	x = cx + 320 - ptext_w(F_MD, path) / 2;
	ptext(s, x, cy + 208, F_MD, path, C_SEC);
	x = cx + 320 - ptext_w(F_SM,
	    "This file replays the installation unattended — "
	    "see installerconfig in bsdinstall(8).") / 2;
	ptext(s, x, cy + 244, F_SM,
	    "This file replays the installation unattended — "
	    "see installerconfig in bsdinstall(8).", C_SEC);
	x = cx + 320 - ptext_w(F_SM, "Press Q to quit · B to go back") / 2;
	ptext(s, x, cy + 300, F_SM, "Press Q to quit · B to go back", C_MUT);
}
