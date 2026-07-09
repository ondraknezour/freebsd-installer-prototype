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

/* mouse hotspots, rebuilt on every screen draw */
enum {
	HID_NONE = 0, HID_BACK, HID_CONT, HID_LIVE, HID_RESCUE,
	HID_OPT0, HID_OPT1, HID_OPT2, HID_ENC,
	HID_FLD0, HID_FLD1, HID_FLD2, HID_FLD3,
	HID_HW0, HID_HW1, HID_HW2, HID_HW3,
};
void hot_reset(void);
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

/* screens */
void screen_welcome(surface *s, int pressed);
void screen_location(surface *s, int focus);
void screen_hardware(surface *s, const hwitem *it, int n,
    const int *checked, int focus);
void screen_disk(surface *s, int sel, int focus, int encrypt);
void screen_accounts(surface *s, const char *host, const char *pw, int focus);
void screen_summary(surface *s, int disk_sel, int enc, const char *host);
void screen_done(surface *s, const char *path);

#endif
