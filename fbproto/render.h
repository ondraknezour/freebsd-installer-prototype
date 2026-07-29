/*
 * render.h — portable software renderer for the FreeBSD installer prototype.
 * BSD-2-Clause.
 */
#ifndef RENDER_H
#define RENDER_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
	uint32_t *px;
	int w, h;
	int stride;             /* pixels per row */
} surface;

#define C_CANVAS   0xf7f6f2
#define C_CARD     0xffffff
#define C_BORDER   0xe2dfd7
#define C_HAIR     0xe6e3db
#define C_RED      0xa02c2c
#define C_TEXT     0x26221e
#define C_SEC      0x7a746a
#define C_MUT      0x9a948a
#define C_SEG      0xd8d5cd
#define C_HDR      0x4a453e

void fill(surface *s, uint32_t rgb);
void rect(surface *s, int x, int y, int w, int h, uint32_t rgb);
void rect_a(surface *s, int x, int y, int w, int h, uint32_t rgb, uint8_t a);
void rrect(surface *s, int x, int y, int w, int h, int r, uint32_t rgb);
void rrect_a(surface *s, int x, int y, int w, int h, int r, uint32_t rgb, uint8_t a);
void rrect_line(surface *s, int x, int y, int w, int h, int r, int t, uint32_t rgb);
void circle(surface *s, int cx, int cy, int r, uint32_t rgb);
void ring(surface *s, int cx, int cy, int r, int t, uint32_t rgb);

/* proportional text (DejaVu, embedded): F_SM 15px, F_SMB bold 15px,
 * F_MD 20px, F_LG bold 30px. Monospace fallback: text8 (Terminus 8x16). */
enum { F_SM, F_MD, F_LG, F_SMB };
int ptext(surface *s, int x, int y, int f, const char *utf8, uint32_t rgb);
int ptext_w(int f, const char *utf8);
int text8(surface *s, int x, int y, const char *utf8, uint32_t rgb, int bold);
int text8_width(const char *utf8);

/* interactive element ids — shared by mouse hotspots and keyboard focus */
enum {
	HID_NONE = 0, HID_BACK, HID_CONT, HID_LIVE, HID_RESCUE,
	HID_OPT0, HID_OPT1, HID_OPT2, HID_OPT3, HID_OPT4, HID_OPT5,
	HID_ENC,
	HID_FLD0, HID_FLD1, HID_FLD2, HID_FLD3, HID_FLD4, HID_FLD5,
	HID_ADDUSER, HID_SAVE, HID_SKIP,
	HID_HW0, HID_HW1, HID_HW2, HID_HW3,
	HID_DD0, HID_DD1, HID_DD2, HID_DD3,
	HID_DD4, HID_DD5, HID_DD6, HID_DD7,
	HID_DD8, HID_DD9, HID_DD10, HID_DD11,
	HID_ACC,                        /* accordion header toggle */
};

/*
 * Unified focus ring + mouse hotspots.
 *
 * Every screen starts its draw with ui_reset(focus_index). Each
 * interactive element registers itself during drawing via ui_item()
 * (in visual order — that order IS the Tab ring) and gets back whether
 * it currently holds keyboard focus, so it can draw its focused state.
 * After the draw, main can ask how many elements exist (to wrap Tab)
 * and which id is focused (to dispatch Enter/Space). hot_hit() maps a
 * mouse click to the same ids.
 */
void ui_reset(int focus_index);
int ui_item(int x, int y, int w, int h, int id);   /* => nonzero if focused */
int ui_count(void);
int ui_focused_id(void);
int ui_index_of(int id);        /* ring index of id, -1 if absent */
int hot_hit(int x, int y);

/* console numbers shown on the welcome screen (1-based, 0 = unknown) */
void render_console_info(int installer_vt, int log_vt);
void render_set_version(const char *v);

/* hardware probe results */
typedef struct {
	char name[64];          /* human name              */
	char detail[96];        /* driver / source line    */
	int status;             /* 0 auto-loaded, 1 offer from media,
	                           2 offer via download, 3 no driver */
} hwitem;

/* location screen state (owned by main, drawn by the renderer) */
typedef struct {
	int country, tz, lang, kmap;    /* selected option indices     */
	int tz_auto, lang_auto, kmap_auto; /* 1 = still auto-derived   */
	int open;                       /* open dropdown: -1 or 0..3   */
	int open_idx;                   /* highlighted row when open   */
	char clock[48];                 /* live clock line             */
} locstate;

/* option lists behind the four location fields (0 country, 1 tz,
 * 2 language, 3 keymap) */
int loc_option_count(int field);
const char *loc_option_name(int field, int idx);
void loc_country_defaults(int country, int *tz, int *lang, int *kmap);

/* accounts screen state (owned by main, drawn by the renderer) */
typedef struct {
	char pw[32], pw2[32];           /* root password + confirmation */
	char user[32];                  /* optional first user          */
	char userpw[32], userpw2[32];   /* its password + confirmation  */
	int user_open;                  /* user section expanded        */
	int tried;                      /* Continue pressed with bad pw */
} acctstate;

/* network screen state */
typedef struct {
	char name[16];                  /* em0                          */
	char kind[48];                  /* Ethernet / Wi-Fi (chip)      */
	int link;                       /* 1 = link up                  */
	char addr[96];                  /* "DHCP · 192.168.1.42/24 ..." */
	char ip4[48], ip6[64];          /* raw addresses, if any        */
} netif_t;

typedef struct {
	char host[64];
	int host_auto;                  /* still the guessed value      */
	char gw4[48];                   /* default IPv4 route           */
	char dns[48];                   /* first resolv.conf nameserver */
	netif_t ifs[3];
	int nifs, sel;
} netstate;

/* per-interface address configuration (spec screen 06) */
typedef struct {
	int v4mode;                     /* 0 DHCP   1 static  2 off     */
	int v6mode;                     /* 0 SLAAC  1 static  2 off     */
	char v4addr[44], v4gw[44];      /* static IPv4 addr/prefix + gw */
	char v6addr[44], v6gw[44];      /* static IPv6 addr/prefix + gw */
} addrstate;

void screen_network(surface *s, const netstate *st, int focus);
void screen_addresses(surface *s, const addrstate *st, const netstate *ns,
    int focus);

/* optional components (spec screen 08) */
typedef struct {
	int lib32;
	int dev_open;
	int dev[4];             /* src, ports, debug symbols, tests */
} compstate;

/* services at boot (spec screen 12) */
typedef struct {
	int svc[4];             /* sshd, ntpd, powerd, dumpdev */
	int hard_open;
	int hard[12];           /* hardening options */
} svcstate;

#define SVC_NHARD 12
const char *svc_hard_label(int idx);

void screen_components(surface *s, const compstate *st, int focus);
void screen_services(surface *s, const svcstate *st, int focus);

/* screens */
void screen_welcome(surface *s, int pressed, int focus);
void screen_location(surface *s, const locstate *st, int focus);
void screen_hardware(surface *s, const hwitem *it, int n,
    const int *checked, int focus, const char *autoline);
void screen_disk(surface *s, int sel, int focus, int encrypt);
void screen_accounts(surface *s, const acctstate *st, int focus);
void screen_summary(surface *s, int disk_sel, int enc, const char *host,
    int focus, int saved);
void screen_done(surface *s, const char *path);

#endif
