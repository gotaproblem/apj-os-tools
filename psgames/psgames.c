/*
 * psgames.c - PSGAMES, the APJ-OS games launcher.
 *
 * A wheel of box art: the selected game big in the middle, its
 * neighbours shrinking away on an arc either side. Left/Right (or the
 * mouse wheel, or a click on a side card) turns it; Return, Play, or a
 * double click on any card starts that game in the ST Box.
 *
 * Starting a game is STBOX.PRG's job, not this program's: it is run with
 * the disk image as its argument, exactly as if the image had been given
 * to it on the desktop. If a box is already running the image goes
 * straight into its drive A: through the STBOX NatFeat and the box is
 * reset, so a second box is never started over the first.
 *
 * Long names with spaces ("Turrican II (1991)(Rainbow Arts).st") cannot
 * go through shel_write: XaAES's ARGV builder splits the tail on spaces
 * and its quote handling drops the quoted argument (xa_shel.c
 * parse_tail). Those launches go through Pexec(100) with an ARGV
 * environment instead, which mintlib reads without splitting - the same
 * way a shell starts a GEM program.
 *
 * Pictures come from the games folder (see gamelib.c). PNG and JPEG are
 * decoded and scaled on the Pi by the PSIMG NatFeat, straight into screen
 * format; .PI1/.NEO (or an emulator without PSIMG) are decoded here on the
 * 68k. Either way a game at a time, once the wheel has stopped moving.
 * The game list is kept in <games folder>\PSGAMES.IDX and used again at start
 * while no folder in it has changed, so starting does not mean scanning.
 * Each is kept as four cards in screen format - one per card size - so a
 * step of the wheel is seven blits and nothing is ever erased under a
 * card. The rules from MP3GEM, PSMON and PDFGEM hold: strings are
 * compared before repainting, a hover repaints two widgets, the screen
 * lock is taken once per change and the pointer is hidden only when it is
 * over what is being painted.
 *
 * The games folder is APJ-OS's setting games_path (APJ-OS Settings, ST
 * Box tab), kept in psctrl.cfg through the PSCTRL NatFeat: read at every
 * scan, and asked for and written there the first time PSGAMES runs with
 * none set. Everything else is PSGAMES's own, in <boot>:\PSGAMES.INF (the
 * tools live on the read-only share):
 *
 *   folder=Z:\GAMES          only on an emulator without games_path
 *   stbox=S:\...\STBOX.PRG   where STBOX.PRG is (asked for if not found)
 *   args=1280x800            extra STBOX.PRG arguments (size, st/ste, ...)
 *   cache=16                 games whose pictures are kept decoded
 *   onlaunch=stay            stay | quit
 *   scale=0                  skin sheet: 0 by screen, 100 / 125 / 175
 *   win=x,y,w,h              the window
 *   last=Z:\GAMES\...        the game that was selected
 */

#include <gem.h>
#include <osbind.h>
#include <mint/mintbind.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>
#define APJGUI_IMPL
#include "../apjgui/apjgui.h"
#include "../apjgui/apjskin.h"
#include "gameui.h"
#include "gamelib.h"

/* ---- NatFeat stubs (0x7300 GET_ID / 0x7301 CALL; harmless on real HW) ---- */
__asm__(
"   .text\n"
"   .globl _nf_id\n"
"_nf_id:\n"
"   .word 0x7300\n"
"   rts\n"
"   .globl _nf_call\n"
"_nf_call:\n"
"   .word 0x7301\n"
"   rts\n"
);
extern long nf_id(const char *name);
extern long nf_call(long id, ...);

/* STBOX sub-ops - keep in step with enum nf_stbox_ops in atari_natfeat.cpp */
#define SB_STATUS   3
#define SB_RESET    2
#define SB_DISKA   11

/* PSCTRL settings protocol (psctrl_settings.h): the games folder is
 * the setting "games_path", found by name */
#define NF_PS_GETSTR    3L
#define NF_PS_COUNT     5L
#define NF_PS_DESCRIBE  6L
#define NF_PS_SAVE      7L
#define NF_PS_SETSTR    8L
#define NF_PS_SETAPI   11L
#define PS_R_OK         0L

/* PSIMG (platforms/atari/psimg/psimg.h): the Pi decodes and scales a
 * picture and copies it into our buffer in screen format */
#define PSIMG_LOAD      1L
#define PSIMG_INFO      2L
#define PSIMG_STRETCH   0L

#define VA_START    0x4711

#define NAMELEN   256
#define PATHLEN   512
#define WIN_KIND  (NAME | CLOSER | FULLER | MOVER | SIZER | SMALLER)

/* ---------------------------------------------------------------- state -- */
static short vh;
static short win = -1;
static short wx, wy, ww, wh;
static int   iconified = 0;
static short planes = 32;
static long  sbid = 0;                      /* STBOX NatFeat, 0 = none */
static long  psid = 0;                      /* PSCTRL NatFeat, 0 = none */
static long  imgid = 0;                     /* PSIMG NatFeat, 0 = none */
static long  gp_row = -1;                   /* its games_path setting, -1 = none */
static char  folder[PATHLEN] = "";          /* the games folder, as GEMDOS sees it */

static GAMEUI ui;
static GRECT m1r;
static short m1flag = MO_ENTER;
static short min_out_w = 0, min_out_h = 0;

/* .INF */
static char  inf_folder[PATHLEN] = "";
static char  inf_stbox[PATHLEN] = "";
static char  inf_args[128] = "";
static char  inf_last[PATHLEN] = "";
/* games are the images in the games folder itself - Z:\\, Y:\\ - never in
 * folders under it; only its ART folder is looked in, for the pictures */
static const short inf_depth = 0;
static short inf_cache = 16, inf_quit = 0, inf_scale_v = 0;
static short inf_x = -1, inf_y = -1, inf_w = 0, inf_h = 0;

/* what is on screen, so a string that has not changed costs nothing */
static char s_count[32], s_meta[200], s_status[200], s_busy[32];
static char shown_count[32], shown_title[GL_TITLELEN], shown_sub[GL_TITLELEN];
static char shown_meta[200], shown_status[200], shown_busy[32];
static int   status_sticky = 0;             /* a message, not the key help */

static clock_t last_move = 0;

#define HELP "Left/Right turn the wheel   Return play   Tab version   A-Z jump   ^O folder   ^R rescan"

/* ---------------------------------------------------------- picture cache -- */
typedef struct
{
	long  game;                         /* -1 = free                         */
	short state;                        /* 1 = cards ready, 2 = no picture   */
	void *mem;                          /* the four cards, one block         */
	MFDB  m[GU_NCLS];
	long  used;
} CARDS;

#define CACHE_MAX 64
static CARDS cache[CACHE_MAX];
static short ncache = 16;
static long  use_tick = 0;
static short cache_w[GU_NCLS], cache_h[GU_NCLS];    /* the sizes it was built for */

static void cache_flush(void)
{
	short i;

	for (i = 0; i < CACHE_MAX; i++)
	{
		if (cache[i].mem)
			gl_mfree(cache[i].mem);
		memset(&cache[i], 0, sizeof(cache[i]));
		cache[i].game = -1;
	}
	memcpy(cache_w, ui.cardw, sizeof(cache_w));
	memcpy(cache_h, ui.cardh, sizeof(cache_h));
}

static CARDS *cache_find(long g)
{
	short i;

	for (i = 0; i < ncache; i++)
		if (cache[i].game == g)
			return &cache[i];
	return NULL;
}

static int visible(long g)
{
	return gameui_slot_of(&ui, g) != -99;
}

/* a free entry, or the least recently used one that is not on screen */
static CARDS *cache_take(void)
{
	short i, best = -1;

	for (i = 0; i < ncache; i++)
		if (cache[i].game < 0)
			return &cache[i];
	for (i = 0; i < ncache; i++)
		if (!visible(cache[i].game) && (best < 0 || cache[i].used < cache[best].used))
			best = i;
	if (best < 0)
		return NULL;
	if (cache[best].mem)
		gl_mfree(cache[best].mem);
	memset(&cache[best], 0, sizeof(cache[best]));
	cache[best].game = -1;
	return &cache[best];
}

static const char *title_of(void *c, long i)
{
	const GL_GAME *g = gl_game(i);

	(void)c;
	return g ? g->title : "";
}

static short disks_of(void *c, long i, short *have)
{
	const GL_GAME *g = gl_game(i);

	(void)c;
	if (!g) {
		*have = 0;
		return 0;
	}
	*have = g->have;
	return g->disks;
}

static const MFDB *art_of(void *c, long i, short cls)
{
	CARDS *e;

	(void)c;
	if (cls < 0 || cls >= GU_NCLS)
		return NULL;
	e = cache_find(i);
	if (!e || e->state != 1 || !e->m[cls].fd_addr)
		return NULL;
	e->used = ++use_tick;
	return &e->m[cls];
}

static long card_rgb(void)
{
	return apj_skin_ok() ? apj_skin_rgb(APJ_R_PANEL) : apj_rgb[APJ_R_PANEL];
}

static long ring_rgb(void)
{
	return apj_skin_ok() ? apj_skin_rgb(APJ_R_ACCENT) : apj_rgb[APJ_R_ACCENT];
}

/* room for the four cards of a new entry: drop pictures that are off screen */
static void *cards_alloc(CARDS *e, long bytes)
{
	void *m = gl_malloc((size_t)bytes);

	while (!m) {
		CARDS *v = NULL;
		short i;

		for (i = 0; i < ncache; i++)
			if (&cache[i] != e && cache[i].mem && !visible(cache[i].game) &&
			    (!v || cache[i].used < v->used))
				v = &cache[i];
		if (!v)
			break;
		gl_mfree(v->mem);
		memset(v, 0, sizeof(*v));
		v->game = -1;
		m = gl_malloc((size_t)bytes);
	}
	return m;
}

static int is_ext(const char *p, const char *e)
{
	const char *d = strrchr(p, '.');

	return d && !strcasecmp(d + 1, e);
}

/*
 * PNG and JPEG on the Pi: PSIMG decodes the picture and scales it to each
 * card's picture size, in screen format, straight into our buffer - tens
 * of milliseconds of ARM per card instead of seconds of 68k for the
 * decode. The 68k only copies rows onto the card (gl_card_dev). 1 = done
 * (or failed for good), 0 = not ours: the 68k decodes it (.PI1, .NEO, an
 * emulator without PSIMG).
 */
static int build_cards_host(CARDS *e, const GL_GAME *g, long bytes)
{
	long w, h, bpp = planes == 16 ? 2 : 4, off = 0;
	int c, ring = gameui_ringw();
	void *pic;

	if (!imgid || !(is_ext(g->art, "png") || is_ext(g->art, "jpg") || is_ext(g->art, "jpeg")))
		return 0;
	w = nf_call(imgid | PSIMG_INFO, g->art, 0L);
	h = nf_call(imgid | PSIMG_INFO, g->art, 1L);
	if (w <= 0 || h <= 0 || w > 16384 || h > 16384)
		return 1;                           /* not a picture: no art, state 2 */
	e->mem = cards_alloc(e, bytes);
	pic = gl_malloc((size_t)ui.cardw[0] * ui.cardh[0] * bpp);
	if (!e->mem || !pic) {
		gl_mfree(pic);
		return 1;
	}
	for (c = 0; c < GU_NCLS; c++) {
		int cw = ui.cardw[c], ch = ui.cardh[c], in = c ? 0 : ring, fw, fh;
		MFDB *m = &e->m[c];

		if (cw <= 0 || ch <= 0)
			continue;
		gl_fit_size((int)w, (int)h, 100, cw - 2 * in, ch - 2 * in, &fw, &fh);
		if (nf_call(imgid | PSIMG_LOAD, g->art, pic, (long)fw, (long)fh,
		            (long)planes, PSIMG_STRETCH) != 0)
			break;
		m->fd_addr = (char *)e->mem + off;
		m->fd_w = (short)cw;
		m->fd_h = (short)ch;
		m->fd_wdwidth = (short)(cw / 16);
		m->fd_stand = 0;
		m->fd_nplanes = planes;
		m->fd_r1 = m->fd_r2 = m->fd_r3 = 0;
		gl_card_dev(m->fd_addr, cw, ch, planes, card_rgb(), pic, fw, fh,
		            c == 0 ? ring_rgb() : -1L, ring);
		off += (long)cw * ch * bpp;
	}
	gl_mfree(pic);
	if (e->m[0].fd_addr)
		e->state = 1;
	return 1;
}

/*
 * Decode one game's picture and build its four cards. The big pass (the
 * picture down to the centre card) is done once; the smaller cards are
 * made from the centre one.
 */
static void build_cards(long gi)
{
	const GL_GAME *g = gl_game(gi);
	CARDS *e;
	unsigned char *src, *c0 = NULL;
	int sw, sh, aspect, c, ring = gameui_ringw(), c0w = 0, c0h = 0;
	long bytes = 0, off = 0, bpp = planes == 16 ? 2 : 4;

	if (!g || !g->art || cache_find(gi) || ui.cardw[0] <= 0)
		return;
	e = cache_take();
	if (!e)
		return;
	e->game = gi;
	e->state = 2;                           /* until it works */
	e->used = ++use_tick;

	for (c = 0; c < GU_NCLS; c++)
		bytes += (long)ui.cardw[c] * ui.cardh[c] * bpp;
	if (build_cards_host(e, g, bytes))
		return;
	src = gl_load_rgb(g->art, &sw, &sh, &aspect);
	if (!src)
		return;
	e->mem = cards_alloc(e, bytes);
	if (!e->mem) {
		gl_free_rgb(src);
		return;
	}

	for (c = 0; c < GU_NCLS; c++) {
		int cw = ui.cardw[c], ch = ui.cardh[c], in = c ? 0 : ring, fw, fh;
		unsigned char *pic;
		MFDB *m = &e->m[c];

		if (cw <= 0 || ch <= 0)
			continue;
		if (c == 0)
			gl_fit_size(sw, sh, aspect, cw - 2 * in, ch - 2 * in, &fw, &fh);
		else
			gl_fit_size(c0w, c0h, 100, cw, ch, &fw, &fh);
		pic = (unsigned char *)gl_malloc((size_t)fw * fh * 3);
		if (!pic)
			break;
		if (c == 0) {
			gl_scale(src, sw, sh, pic, fw, fh);
			c0 = pic; c0w = fw; c0h = fh;
			gl_free_rgb(src);           /* the big one is done with */
			src = NULL;
		} else
			gl_scale(c0, c0w, c0h, pic, fw, fh);
		m->fd_addr = (char *)e->mem + off;
		m->fd_w = (short)cw;
		m->fd_h = (short)ch;
		m->fd_wdwidth = (short)(cw / 16);
		m->fd_stand = 0;
		m->fd_nplanes = planes;
		m->fd_r1 = m->fd_r2 = m->fd_r3 = 0;
		gl_card(m->fd_addr, cw, ch, planes, card_rgb(), pic, fw, fh,
		        c == 0 ? ring_rgb() : -1L, ring);
		off += (long)cw * ch * bpp;
		if (c)
			gl_mfree(pic);
	}
	gl_mfree(c0);
	if (src)
		gl_free_rgb(src);
	if (e->m[0].fd_addr)
		e->state = 1;
}

/* the next game whose picture is wanted: on screen first, centre out,
 * then a couple beyond each end so the next steps are ready */
static long next_wanted(int *on_screen)
{
	short k, reach = (short)(ui.sides + 2);

	if (ui.n <= 0 || ui.cardw[0] <= 0)
		return -1;
	for (k = 0; k <= reach; k++) {
		short s;

		for (s = (short)(k ? -1 : 1); s <= 1; s += 2) {
			long gi;
			const GL_GAME *g;

			if (k <= ui.sides)
				gi = gameui_game_at(&ui, (short)(s * k));
			else if (ui.n > 2L * reach)
				gi = ((ui.sel + s * k) % ui.n + ui.n) % ui.n;
			else
				gi = -1;
			if (gi < 0)
				continue;
			g = gl_game(gi);
			if (g && g->art && !cache_find(gi)) {
				*on_screen = k <= ui.sides;
				return gi;
			}
		}
	}
	return -1;
}

/* how many cards on screen still wait for their picture */
static short pending_on_screen(short *total)
{
	short k, n = 0;

	*total = 0;
	for (k = (short)-ui.sides; k <= ui.sides; k++) {
		long gi = gameui_game_at(&ui, k);
		const GL_GAME *g = gl_game(gi);

		if (!g || !g->art)
			continue;
		(*total)++;
		if (!cache_find(gi))
			n++;
	}
	return n;
}

/* ------------------------------------------------------------- redraw ---- */
static void draw_iconic(const GRECT *c)
{
	(void)c;
	apj_fill(vh, wx, wy, ww, wh, apj_pen(APJ_R_PANEL));
}

static short mouse_off = 0;

static void redraw_begin(const GRECT *area)
{
	short mx, my, mb, ks;

	wind_update(BEG_UPDATE);
	mouse_off = 1;
	if (area) {
		graf_mkstate(&mx, &my, &mb, &ks);
		if (mx < area->g_x || my < area->g_y ||
		    mx >= area->g_x + area->g_w || my >= area->g_y + area->g_h)
			mouse_off = 0;
	}
	if (mouse_off)
		graf_mouse(M_OFF, NULL);
}

static void redraw_end(void)
{
	apj_clip_off(vh);
	if (mouse_off)
		graf_mouse(M_ON, NULL);
	wind_update(END_UPDATE);
}

/* walk the AES rectangle list, clip, and call fn for each visible part */
static void redraw_at(void (*fn)(const GRECT *), const GRECT *d)
{
	GRECT r;

	if (d->g_w <= 0 || d->g_h <= 0)
		return;
	if (iconified)
		fn = draw_iconic;
	wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
	while (r.g_w && r.g_h) {
		GRECT i = r;

		if (rc_intersect((GRECT *)d, &i)) {
			apj_clip(vh, i.g_x, i.g_y, i.g_w, i.g_h);
			fn(&i);
		}
		wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
	}
}

static void redraw(void (*fn)(const GRECT *), const GRECT *d)
{
	if (win < 0 || d->g_w <= 0 || d->g_h <= 0)
		return;
	redraw_begin(d);
	redraw_at(fn, d);
	redraw_end();
}

static short drawing_card;
static short drawing_widget;

static void draw_all(const GRECT *c)    { gameui_draw_clip(&ui, vh, c); }
static void draw_band(const GRECT *c)   { ui.clip = *c; gameui_draw_band(&ui, vh);   ui.clip = ui.work; }
static void draw_info(const GRECT *c)   { ui.clip = *c; gameui_draw_info(&ui, vh);   ui.clip = ui.work; }
static void draw_status(const GRECT *c) { ui.clip = *c; gameui_draw_status(&ui, vh); ui.clip = ui.work; }
static void draw_card(const GRECT *c)   { ui.clip = *c; gameui_draw_card(&ui, vh, drawing_card); ui.clip = ui.work; }
static void draw_widget(const GRECT *c) { ui.clip = *c; gameui_draw_widget(&ui, vh, drawing_widget); ui.clip = ui.work; }

static void remember_shown(void)
{
	strcpy(shown_count, s_count);
	strncpy(shown_title, ui.title ? ui.title : "", sizeof(shown_title) - 1);
	strncpy(shown_sub, ui.sub ? ui.sub : "", sizeof(shown_sub) - 1);
	strcpy(shown_meta, s_meta);
	strcpy(shown_status, s_status);
	strcpy(shown_busy, s_busy);
}

static void redraw_all(void)
{
	GRECT w;

	w.g_x = wx; w.g_y = wy; w.g_w = ww; w.g_h = wh;
	if (!iconified)
		redraw(draw_all, &w);
	remember_shown();
}

/* the cards showing these games, under one screen lock */
static void redraw_cards(int all, long only)
{
	GRECT box;
	short k, x1, y1;

	if (iconified || win < 0 || ui.cardw[0] <= 0)
		return;
	box = ui.card[0];
	for (k = 0; k < GU_NCARD; k++) {           /* the wheel's bounding box */
		GRECT *r = &ui.card[k];

		if (r->g_w <= 0)
			continue;
		if (box.g_w <= 0) {
			box = *r;
			continue;
		}
		x1 = (short)(box.g_x + box.g_w > r->g_x + r->g_w ? box.g_x + box.g_w : r->g_x + r->g_w);
		y1 = (short)(box.g_y + box.g_h > r->g_y + r->g_h ? box.g_y + box.g_h : r->g_y + r->g_h);
		if (r->g_x < box.g_x) box.g_x = r->g_x;
		if (r->g_y < box.g_y) box.g_y = r->g_y;
		box.g_w = (short)(x1 - box.g_x);
		box.g_h = (short)(y1 - box.g_y);
	}
	redraw_begin(&box);
	for (k = (short)-ui.sides; k <= ui.sides; k++) {
		if (!all && gameui_game_at(&ui, k) != only)
			continue;
		drawing_card = k;
		redraw_at(draw_card, &ui.card[GU_SIDES + k]);
	}
	redraw_end();
}

static void redraw_widget(short id)
{
	GRECT r;

	gameui_widget_rect(&ui, id, &r);
	if (r.g_w > 0 && !iconified) {
		drawing_widget = id;
		redraw(draw_widget, &r);
	}
}

/* the count badge sits in the band's left part, which holds no tiles */
static void count_rect(GRECT *r)
{
	GRECT f;

	gameui_widget_rect(&ui, W_FOLDER, &f);
	*r = ui.band;
	if (f.g_w > 0)
		r->g_w = (short)(f.g_x - ui.band.g_x);
	r->g_h = (short)(r->g_h - 1);               /* not the hairline */
}

/* format the strings for the selection and repaint what changed */
static void sync_text(int paint)
{
	const GL_GAME *g = gl_game(ui.sel);
	short pend, tot;

	if (ui.n > 0)
		sprintf(s_count, "%ld / %ld", ui.sel + 1, ui.n);
	else
		s_count[0] = 0;

	if (g) {
		ui.title = g->title;
		ui.sub = g->tags;
		s_meta[0] = 0;
		strncat(s_meta, g->dir[0] ? g->dir : "(top folder)", 120);
		if (g->disks > 1 && g->have < g->disks)
			sprintf(s_meta + strlen(s_meta), "  |  %d disks, %d here - some are missing",
			        (int)g->disks, (int)g->have);
		else if (g->disks > 1)
			sprintf(s_meta + strlen(s_meta), "  |  %d disks", (int)g->disks);
		if (g->ste)
			strcat(s_meta, "  |  STE");
		if (!g->art)
			strcat(s_meta, "  |  no picture");
		if (g->nver > 1)
			sprintf(s_meta + strlen(s_meta), "  |  version %d of %d (Tab)",
			        (int)g->cur + 1, (int)g->nver);
	} else {
		ui.title = ui.sub = NULL;
		s_meta[0] = 0;
	}
	ui.meta = s_meta;

	if (!status_sticky)
		strcpy(s_status, ui.n > 0 ? HELP : "");
	pend = pending_on_screen(&tot);
	if (pend > 0)
		sprintf(s_busy, "art %d/%d", (int)(tot - pend), (int)tot);
	else
		s_busy[0] = 0;

	if (!paint || iconified)
		return;
	if (strcmp(shown_count, s_count)) {
		GRECT r;

		count_rect(&r);
		redraw(draw_band, &r);
		strcpy(shown_count, s_count);
	}
	if (strcmp(shown_title, ui.title ? ui.title : "") ||
	    strcmp(shown_sub, ui.sub ? ui.sub : "") || strcmp(shown_meta, s_meta)) {
		redraw(draw_info, &ui.info);
		strncpy(shown_title, ui.title ? ui.title : "", sizeof(shown_title) - 1);
		strncpy(shown_sub, ui.sub ? ui.sub : "", sizeof(shown_sub) - 1);
		strcpy(shown_meta, s_meta);
	}
	if (strcmp(shown_status, s_status) || strcmp(shown_busy, s_busy)) {
		redraw(draw_status, &ui.stat);
		strcpy(shown_status, s_status);
		strcpy(shown_busy, s_busy);
	}
}

static void say(const char *msg)
{
	strncpy(s_status, msg, sizeof(s_status) - 1);
	s_status[sizeof(s_status) - 1] = 0;
	status_sticky = 1;
	sync_text(1);
}

/* ------------------------------------------------------------- moving ---- */
static void set_sel(long n)
{
	if (ui.n <= 0)
		return;
	n %= ui.n;
	if (n < 0)
		n += ui.n;
	if (n == ui.sel)
		return;
	ui.sel = n;
	status_sticky = 0;
	last_move = clock();
	redraw_cards(1, -1);
	sync_text(1);
}

static void step(long d)
{
	if (ui.n <= 0)
		return;
	if (ui.n > 2L * ui.sides)                   /* the wheel goes round */
		set_sel(ui.sel + d);
	else {
		long n = ui.sel + d;

		if (n < 0) n = 0;
		if (n >= ui.n) n = ui.n - 1;
		set_sel(n);
	}
}

/* --------------------------------------------------------------- .INF ---- */
static long boot_drive_sv(void) { return *(volatile short *)0x446L; }

static void inf_path(char *out)
{
	long d = Supexec(boot_drive_sv);

	if (d < 0 || d > 25)
		d = 2;                              /* C: */
	sprintf(out, "%c:\\PSGAMES.INF", (char)('A' + d));
}

/*
 * The saved scan lives with the games: <games folder>\PSGAMES.IDX, so it
 * travels with the share and every machine that uses the share uses it.
 * If the games folder cannot be written (a read-only hostfs drive) it
 * goes to <boot drive>:\PSGAMES.IDX instead, and is looked for there.
 */
static void idx_in_folder(char *out, long n)
{
	size_t l = strlen(folder);

	if (l + 14 >= (size_t)n) {
		out[0] = 0;
		return;
	}
	strcpy(out, folder);
	if (l && out[l - 1] != '\\')
		strcat(out, "\\");
	strcat(out, "PSGAMES.IDX");
}

static void idx_on_boot(char *out)
{
	inf_path(out);
	strcpy(out + strlen(out) - 3, "IDX");
}

/* value of key= to the end of its line */
static int inf_get(const char *buf, const char *key, char *out, int n)
{
	const char *p = buf;
	size_t kl = strlen(key);

	while (p && *p) {
		if (!strncmp(p, key, kl) && p[kl] == '=') {
			int i = 0;

			p += kl + 1;
			while (*p && *p != '\r' && *p != '\n' && i < n - 1)
				out[i++] = *p++;
			out[i] = 0;
			return 1;
		}
		p = strchr(p, '\n');
		if (p)
			p++;
	}
	return 0;
}

static void inf_load(void)
{
	char path[32], v[PATHLEN];
	static char buf[4096];
	long fh, got;

	inf_path(path);
	fh = Fopen(path, 0);
	if (fh < 0)
		return;
	got = Fread((short)fh, (long)sizeof(buf) - 1, buf);
	Fclose((short)fh);
	if (got <= 0)
		return;
	buf[got] = 0;
	inf_get(buf, "folder", inf_folder, (int)sizeof(inf_folder));
	inf_get(buf, "stbox", inf_stbox, (int)sizeof(inf_stbox));
	inf_get(buf, "args", inf_args, (int)sizeof(inf_args));
	inf_get(buf, "last", inf_last, (int)sizeof(inf_last));
	if (inf_get(buf, "cache", v, (int)sizeof(v)))
		inf_cache = (short)atoi(v);
	if (inf_get(buf, "onlaunch", v, (int)sizeof(v)))
		inf_quit = !strcmp(v, "quit");
	if (inf_get(buf, "scale", v, (int)sizeof(v)))
		inf_scale_v = (short)atoi(v);
	if (inf_get(buf, "win", v, (int)sizeof(v))) {
		int x, y, w, h;

		if (sscanf(v, "%d,%d,%d,%d", &x, &y, &w, &h) == 4 && w > 0 && h > 0) {
			inf_x = (short)x; inf_y = (short)y; inf_w = (short)w; inf_h = (short)h;
		}
	}
	if (inf_cache < 2 * GU_SIDES + 1) inf_cache = 2 * GU_SIDES + 1;
	if (inf_cache > CACHE_MAX) inf_cache = CACHE_MAX;
}

static void inf_save(void)
{
	char path[32];
	static char buf[4096];
	long fh;
	short cx, cy, cw, ch;
	const GL_GAME *g = gl_game(ui.sel);

	inf_path(path);
	if (win >= 0 && !iconified) {
		wind_get(win, WF_CURRXYWH, &cx, &cy, &cw, &ch);
		inf_x = cx; inf_y = cy; inf_w = cw; inf_h = ch;
	}
	if (g)
		strcpy(inf_last, g->path);
	sprintf(buf, "folder=%s\r\nstbox=%s\r\nargs=%s\r\ncache=%d\r\n"
	             "onlaunch=%s\r\nscale=%d\r\nwin=%d,%d,%d,%d\r\nlast=%s\r\n",
	        inf_folder, inf_stbox, inf_args, (int)inf_cache,
	        inf_quit ? "quit" : "stay", (int)apj_skin_preferred(),
	        (int)inf_x, (int)inf_y, (int)inf_w, (int)inf_h, inf_last);
	fh = Fcreate(path, 0);
	if (fh < 0)
		return;
	Fwrite((short)fh, (long)strlen(buf), buf);
	Fclose((short)fh);
}

/* ------------------------------------------------------- games folder ---- */
/* the games_path row, by name, so no index is compiled in */
static void find_games_path(void)
{
	static unsigned char d[512];
	long n, i;

	gp_row = -1;
	psid = nf_id("PSCTRL");
	if (!psid)
		return;
	n = nf_call(psid | NF_PS_SETAPI);
	if (n <= 0 || n == -1L)
		return;
	n = nf_call(psid | NF_PS_COUNT);
	if (n <= 0 || n > 1000)
		return;
	for (i = 0; i < n; i++) {
		if (nf_call(psid | NF_PS_DESCRIBE, i, d, (long)sizeof(d)) <= 0)
			break;
		d[23] = 0;                          /* name: bytes 0..23 */
		if (!strcmp((const char *)d, "games_path")) {
			gp_row = i;
			return;
		}
	}
}

/*
 * The folder from APJ-OS Settings. "(none)" = not set; a host path
 * (/home/...) = set, but on no hostfs drive, so the Atari cannot open
 * it - treated as not set, and said so. Without the setting (an older
 * emulator) the .INF's folder= stands in.
 */
static int folder_unreachable = 0;

static void folder_load(void)
{
	char buf[PATHLEN];
	long n;

	folder_unreachable = 0;
	if (gp_row < 0) {
		strcpy(folder, inf_folder);
		return;
	}
	buf[0] = 0;
	n = nf_call(psid | NF_PS_GETSTR, gp_row, buf, (long)sizeof(buf));
	if (n < 0 || n >= (long)sizeof(buf))
		buf[0] = 0;
	else
		buf[n] = 0;
	if (buf[0] == '/') {
		folder_unreachable = 1;
		buf[0] = 0;
	}
	if (!strcmp(buf, "(none)"))
		buf[0] = 0;
	strcpy(folder, buf);
}

/* 1 = kept; into psctrl.cfg when the emulator has the setting */
static int folder_store(const char *dir)
{
	if (gp_row < 0) {
		strncpy(inf_folder, dir, sizeof(inf_folder) - 1);
		inf_folder[sizeof(inf_folder) - 1] = 0;
		strcpy(folder, inf_folder);
		inf_save();
		return 1;
	}
	if (nf_call(psid | NF_PS_SETSTR, gp_row, dir) != PS_R_OK) {
		say("That folder is not on a hostfs drive the emulator can reach - pick another");
		return 0;
	}
	if (nf_call(psid | NF_PS_SAVE, 0L) != PS_R_OK)
		say("Games folder set, but psctrl.cfg could not be written - see the emulator console");
	folder_load();
	return 1;
}

/* ---------------------------------------------------------------- scan ---- */
/*
 * The game list. At start (force 0) the saved scan is used if no folder
 * in it has changed since - one stat per folder - so the wheel is up at
 * once; otherwise, and on ^R / the rescan button / a new folder (force
 * 1), the folder is scanned and the result saved for next time.
 */
static void rescan_as(int force)
{
	long n = -1;
	char idx[PATHLEN], bidx[32];
	const GL_GAME *cur = gl_game(ui.sel);
	char keep[PATHLEN];

	keep[0] = 0;
	if (cur)
		strcpy(keep, cur->path);
	else if (inf_last[0])
		strcpy(keep, inf_last);

	cache_flush();
	ui.n = 0;
	ui.sel = 0;
	folder_load();                          /* APJ-OS Settings may have changed it */
	if (!folder[0]) {
		ui.empty = folder_unreachable
		    ? "The games folder in APJ-OS Settings is on no hostfs drive - press ^O to pick one"
		    : "No games folder yet - press ^O (or the folder button) to pick one";
		gl_free();
		status_sticky = 0;
		sync_text(0);
		redraw_all();
		return;
	}
	idx_in_folder(idx, (long)sizeof(idx));
	idx_on_boot(bidx);
	strcpy(s_status, force ? "Looking for games..." : "Checking the games list...");
	status_sticky = 1;
	if (!iconified)
		redraw(draw_status, &ui.stat);
	graf_mouse(BUSYBEE, NULL);
	if (!force && idx[0])
		n = gl_load_index(idx, folder, inf_depth);
	if (!force && n < 0)
		n = gl_load_index(bidx, folder, inf_depth);
	if (n < 0) {
		n = gl_scan(folder, inf_depth);
		if (n >= 0 && (!idx[0] || gl_save_index(idx, folder, inf_depth) != 0))
			gl_save_index(bidx, folder, inf_depth);
	}
	graf_mouse(ARROW, NULL);
	status_sticky = 0;

	if (n < 0) {
		gl_free();
		ui.empty = "The games folder could not be opened - press ^O to pick another";
		n = 0;
	} else if (n == 0)
		ui.empty = "No .ST or .MSA disk images in the games folder";
	ui.n = n;
	if (keep[0]) {
		long i = gl_find_path(keep);

		if (i >= 0)
			ui.sel = i;
	}
	if (n > 0) {
		sprintf(s_status, "%ld games, %ld with a picture   -   " HELP, n, gl_with_art());
		status_sticky = 1;
	}
	last_move = 0;
	sync_text(0);
	redraw_all();
}

/* the folder of any file the user picks in it */
/*
 * Where the games folder starts out: games-share, the hostfs drive Z: (as
 * PSFDD's picker). Only the starting point - ^O can point it at any folder
 * on any drive (another share, games-list say, on its own hostfs drive);
 * the selector opens at the current one.
 */
#define GAMES_ROOT  "Z:\\"

static int root_exists(void)
{
	struct stat st;

	return stat(GAMES_ROOT, &st) == 0 && S_ISDIR(st.st_mode);
}

static void pick_folder(void)
{
	static char fpath[PATHLEN], fname[NAMELEN];
	short button = 0;
	char *bs;

	if (folder[0]) {
		strncpy(fpath, folder, sizeof(fpath) - 6);
		fpath[sizeof(fpath) - 6] = 0;
		if (fpath[strlen(fpath) - 1] != '\\')
			strcat(fpath, "\\");
	} else
		strcpy(fpath, GAMES_ROOT);
	strcat(fpath, "*.*");
	fname[0] = 0;
	if (!fsel_exinput(fpath, fname, &button, "Pick any game in your games folder") || button != 1)
		return;
	bs = strrchr(fpath, '\\');
	if (!bs)
		return;
	bs[1] = 0;                              /* "Z:\GAMES\": the folder itself */
	if (!folder_store(fpath))
		return;
	inf_last[0] = 0;
	ui.sel = 0;
	inf_save();
	rescan_as(1);
}

/* -------------------------------------------------------------- launch ---- */
static int exists(const char *p)
{
	struct stat st;

	return p[0] && stat(p, &st) == 0 && !S_ISDIR(st.st_mode);
}

static int find_stbox(char *out)
{
	static const char *where[] = {
		"S:\\APJ-OS\\STBOX\\STBOX.PRG",
		"S:\\APJ-OS\\NATFEATS\\STBOX.PRG",
		"S:\\APJ-OS\\STBOX.PRG",
		"C:\\STBOX\\STBOX.PRG",
		"C:\\STBOX.PRG",
		NULL
	};
	char prog[PATHLEN];
	short i;

	if (exists(inf_stbox)) {
		strcpy(out, inf_stbox);
		return 1;
	}
	apj_skin_progdir(prog, (long)sizeof(prog));     /* beside PSGAMES */
	if (prog[0] && strlen(prog) < sizeof(prog) - 12) {
		strcat(prog, "STBOX.PRG");
		if (exists(prog)) {
			strcpy(out, prog);
			return 1;
		}
	}
	for (i = 0; where[i]; i++)
		if (exists(where[i])) {
			strcpy(out, where[i]);
			return 1;
		}
	return 0;
}

static int ask_stbox(char *out)
{
	static char fpath[PATHLEN], fname[NAMELEN];
	short button = 0;
	char *bs;

	strcpy(fpath, "S:\\*.PRG");
	strcpy(fname, "STBOX.PRG");
	if (!fsel_exinput(fpath, fname, &button, "Where is STBOX.PRG?") || button != 1 || !fname[0])
		return 0;
	bs = strrchr(fpath, '\\');
	if (!bs)
		return 0;
	bs[1] = 0;
	if (strlen(fpath) + strlen(fname) >= PATHLEN)
		return 0;
	strcat(fpath, fname);
	if (!exists(fpath))
		return 0;
	strcpy(out, fpath);
	strcpy(inf_stbox, fpath);
	inf_save();
	return 1;
}

/*
 * Pexec(100) with an ARGV environment: our own environment (without any
 * ARGV of ours), then ARGV=, then the arguments one string each. mintlib
 * in the child takes argv from here, spaces and all; the tail carries
 * 0x7F, which is what tells it to.
 */
extern char **environ;

static long run_argv(const char *prog, const char **args, int nargs)
{
	long size = 16, pid;
	char **e, *env, *p, tail[128];
	int i;

	for (e = environ; e && *e; e++)
		if (strncmp(*e, "ARGV=", 5))
			size += (long)strlen(*e) + 1;
	size += 6 + (long)strlen(prog) + 1;
	for (i = 0; i < nargs; i++)
		size += (long)strlen(args[i]) + 1;
	env = (char *)Malloc(size);
	if ((long)env <= 0)
		return -39;                         /* ENSMEM */
	p = env;
	for (e = environ; e && *e; e++)
		if (strncmp(*e, "ARGV=", 5)) {
			strcpy(p, *e);
			p += strlen(p) + 1;
		}
	strcpy(p, "ARGV=");
	p += 6;
	strcpy(p, prog);
	p += strlen(p) + 1;
	for (i = 0; i < nargs; i++) {
		strcpy(p, args[i]);
		p += strlen(p) + 1;
	}
	*p = 0;

	/* the tail, for anything that looks there: what fits */
	tail[0] = 0x7f;
	tail[1] = 0;
	for (i = 0; i < nargs; i++)
		if (strlen(tail + 1) + strlen(args[i]) + 2 < 125) {
			if (i)
				strcat(tail + 1, " ");
			strcat(tail + 1, args[i]);
		}

	pid = Pexec(100, prog, tail, env);
	Mfree(env);                             /* the child has its own copy */
	return pid;
}

static long run_shel(const char *prog, const char **args, int nargs)
{
	char tail[128];
	int i;

	tail[1] = 0;
	for (i = 0; i < nargs; i++) {
		if (i)
			strcat(tail + 1, " ");
		strcat(tail + 1, args[i]);
	}
	tail[0] = (char)strlen(tail + 1);
	return shel_write(SWM_LAUNCH, 1, 0, prog, tail) ? 1 : -1;
}

static void play(void)
{
	const GL_GAME *g = gl_game(ui.sel);
	static char prog[PATHLEN];
	static char extra[128];
	const char *args[12];
	int nargs = 0, spaces = 0, i;
	long r;
	char msg[200];

	if (!g)
		return;

	/* a box is running: the disk goes straight into its drive */
	if (sbid && nf_call(sbid + SB_STATUS) != 0) {
		if (nf_call(sbid + SB_DISKA, g->path) != 0) {
			say("The running ST Box could not load that disk - see the emulator console");
			return;
		}
		nf_call(sbid + SB_RESET);
		sprintf(msg, "%.120s: in the running ST Box's drive A:, box reset", g->title);
		say(msg);
		if (inf_quit)
			goto quit;
		return;
	}

	if (!find_stbox(prog) && !ask_stbox(prog)) {
		say("STBOX.PRG not found - set stbox= in PSGAMES.INF or pick it when asked");
		return;
	}

	args[nargs++] = g->path;
	if (g->ste)
		args[nargs++] = "ste";
	strcpy(extra, inf_args);                /* "1280x800 st" ... */
	{
		char *t = strtok(extra, " ");

		while (t && nargs < 11) {
			args[nargs++] = t;
			t = strtok(NULL, " ");
		}
	}
	for (i = 0; i < nargs; i++)
		if (strchr(args[i], ' '))
			spaces = 1;
	if (strchr(prog, ' '))
		spaces = 1;

	{
		long len = 0;

		for (i = 0; i < nargs; i++)
			len += (long)strlen(args[i]) + 1;
		if (!spaces && len < 124)
			r = run_shel(prog, args, nargs);
		else
			r = run_argv(prog, args, nargs);
	}
	if (r < 0) {
		sprintf(msg, "Could not start %.100s (error %ld)", prog, r);
		say(msg);
		return;
	}
	sprintf(msg, "%.120s: starting in the ST Box", g->title);
	say(msg);
	inf_save();
	if (!inf_quit)
		return;
quit:
	{
		short m[8];

		m[0] = WM_CLOSED; m[1] = gl_apid; m[2] = 0; m[3] = win;
		m[4] = m[5] = m[6] = m[7] = 0;
		appl_write(gl_apid, 16, m);
	}
}

/* --------------------------------------------------------------- layout ---- */
static void compute_min_window(void)
{
	short w, h, d;

	gameui_minsize(vh, &w, &h);
	wind_calc(WC_BORDER, WIN_KIND, 0, 0, w, h, &d, &d, &min_out_w, &min_out_h);
}

static void relayout(void)
{
	wind_get(win, WF_WORKXYWH, &wx, &wy, &ww, &wh);
	gameui_layout(&ui, vh, wx, wy, ww, wh);
	/* new card sizes: every card has to be built again */
	if (memcmp(cache_w, ui.cardw, sizeof(cache_w)) || memcmp(cache_h, ui.cardh, sizeof(cache_h)))
		cache_flush();
}

/* -------------------------------------------------------------- hover ----- */
static void arm_m1(void)
{
	const APJ_LAY *l = ui.hover >= 0 ? apj_lay_find(ui.lay, ui.nlay, ui.hover) : NULL;
	short mx, my, mb, ks;

	if (l) {
		m1r.g_x = l->x; m1r.g_y = l->y; m1r.g_w = l->w; m1r.g_h = l->h;
		m1flag = MO_LEAVE;
		return;
	}
	m1r.g_x = wx; m1r.g_y = wy; m1r.g_w = ww; m1r.g_h = wh;
	graf_mkstate(&mx, &my, &mb, &ks);
	if (mx >= m1r.g_x && mx < m1r.g_x + m1r.g_w && my >= m1r.g_y && my < m1r.g_y + m1r.g_h) {
		/* inside, over nothing: wait for it to move (MO_ENTER on the
		 * window would be true already and evnt_multi would spin) */
		m1r.g_x = (short)(mx - 1); m1r.g_y = (short)(my - 1);
		m1r.g_w = 3; m1r.g_h = 3;
		m1flag = MO_LEAVE;
	} else
		m1flag = MO_ENTER;
}

static int hoverable(short id)
{
	return id == W_FOLDER || id == W_RESCAN || id == W_PLAY ||
	       id == W_LEFT || id == W_RIGHT;
}

/* exactly two widgets: the one left and the one entered */
static void set_hover(short mx, short my)
{
	short h = gameui_hit(&ui, mx, my), old = ui.hover;

	if (!hoverable(h))
		h = -1;
	if (h != old) {
		GRECT a, b, u;

		ui.hover = h;
		gameui_widget_rect(&ui, old, &a);
		gameui_widget_rect(&ui, h, &b);
		if (!iconified && (a.g_w > 0 || b.g_w > 0)) {
			u = a.g_w > 0 ? a : b;
			if (a.g_w > 0 && b.g_w > 0) {
				short x1 = (short)(a.g_x + a.g_w > b.g_x + b.g_w ? a.g_x + a.g_w : b.g_x + b.g_w);
				short y1 = (short)(a.g_y + a.g_h > b.g_y + b.g_h ? a.g_y + a.g_h : b.g_y + b.g_h);

				u.g_x = a.g_x < b.g_x ? a.g_x : b.g_x;
				u.g_y = a.g_y < b.g_y ? a.g_y : b.g_y;
				u.g_w = (short)(x1 - u.g_x);
				u.g_h = (short)(y1 - u.g_y);
			}
			redraw_begin(&u);
			if (a.g_w > 0) { drawing_widget = old; redraw_at(draw_widget, &a); }
			if (b.g_w > 0) { drawing_widget = h;   redraw_at(draw_widget, &b); }
			redraw_end();
		}
	}
	arm_m1();
}

/* -------------------------------------------------------------- input ----- */
/* a button: show it pressed until the mouse button comes up; 1 = released on it */
static int press(short id)
{
	short mx, my, mb, ks;
	GRECT r;
	int on;

	ui.press = id;
	redraw_widget(id);
	evnt_button(1, 1, 0, &mx, &my, &mb, &ks);
	ui.press = -1;
	gameui_widget_rect(&ui, id, &r);
	on = mx >= r.g_x && mx < r.g_x + r.g_w && my >= r.g_y && my < r.g_y + r.g_h;
	redraw_widget(id);
	return on;
}

/*
 * Clicks. The AES counts them: evnt_multi asks for up to two, and returns
 * 2 in the click count for a double click (at the desktop's double-click
 * speed) - the same detection every GEM program and the desktop's icons
 * get. Doing it by hand did not work under XaAES: once the AES has seen a
 * press, the second press of a double click is its to count, and a
 * program asking for single clicks does not get it as a click of its own.
 *
 *   one click on a side card   the wheel turns to it
 *   one click on the centre    says how to play it
 *   double click on any card   that game plays
 */
/*
 * An arrow: one step at once, and while the button is held, a step every
 * eighth of a second after a short pause - the wheel spins under the
 * pointer like a held key. The arrow shows pressed until it is let go.
 */
static void arrow(short id)
{
	short mx, my, mb, ks, kr, br, buf[8], ev;
	long d = id == W_LEFT ? -1 : 1;
	unsigned long wait = 350;

	ui.press = id;
	redraw_widget(id);
	step(d);
	for (;;) {
		ev = evnt_multi(MU_BUTTON | MU_TIMER, 1, 1, 0,
		                0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
		                buf, wait, &mx, &my, &mb, &ks, &kr, &br);
		if (ev & MU_BUTTON)
			break;                          /* let go */
		step(d);
		wait = 120;
	}
	ui.press = -1;
	redraw_widget(id);
}

static void click(short mx, short my, short clicks)
{
	short id = gameui_hit(&ui, mx, my);

	if (id >= W_CARD && id < W_CARD + GU_NCARD) {
		short k = (short)(id - W_CARD - GU_SIDES);
		long g = gameui_game_at(&ui, k);

		if (g < 0)
			return;
		if (clicks >= 2) {                      /* double: play that game */
			if (g != ui.sel)
				set_sel(g);
			play();
		} else if (k != 0)
			step(k);                        /* single: bring it to the centre */
		else
			say("Double-click the picture, or press Return, to play it");
		return;
	}
	if (id == W_LEFT || id == W_RIGHT) {
		arrow(id);
		return;
	}
	if (id == W_PLAY) {
		if (press(W_PLAY) && ui.n > 0)
			play();
	} else if (id == W_FOLDER) {
		if (press(W_FOLDER))
			pick_folder();
	} else if (id == W_RESCAN) {
		if (press(W_RESCAN))
			rescan_as(1);
	}
}

static int key(short kr, short ks)
{
	short scan = (short)((kr >> 8) & 0xff), ascii = (short)(kr & 0xff);
	long big = (ks & 3) ? 10 : 1;               /* Shift: ten at a time */

	switch (scan) {
		case 0x4b: case 0x48: step(-big); return 0;     /* Left, Up      */
		case 0x4d: case 0x50: step(big);  return 0;     /* Right, Down   */
		case 0x47:                                      /* ClrHome       */
			set_sel((ks & 3) ? ui.n - 1 : 0);
			return 0;
		case 0x1c: case 0x72: play(); return 0;         /* Return, Enter */
		case 0x0f: {                                    /* Tab: next version */
			const GL_GAME *g = gl_game(ui.sel);

			if (g && g->nver > 1) {
				short v = (short)((ks & 3) ? g->cur + g->nver - 1 : g->cur + 1);

				gl_set_version(ui.sel, (short)(v % g->nver));
				status_sticky = 0;
				redraw_cards(0, ui.sel);            /* its disks badge */
				sync_text(1);
			}
			return 0;
		}
		case 0x62:                                      /* Help          */
			form_alert(1, "[1][PSGAMES - APJ-OS games launcher|"
			              "Pictures: <game>.PNG/.JPG/.PI1/.NEO|"
			              "beside the game, or in ART\\ under|"
			              "the games folder (by file name|or by title).][ OK ]");
			return 0;
	}
	if (ascii == 0x11)                              /* ^Q */
		return 1;
	if (ascii == 0x0f) { pick_folder(); return 0; } /* ^O */
	if (ascii == 0x12) { rescan_as(1); return 0; }      /* ^R */
	if (ascii > ' ' && ascii < 0x7f && isalnum(ascii)) {
		long i = gl_find_letter(ui.sel, (char)ascii);

		if (i >= 0)
			set_sel(i);
	}
	return 0;
}

/* one picture per tick, once the wheel has been still for a moment */
static int tick(void)
{
	long gi;
	int on_screen = 0;
	short k;

	if (iconified || ui.n <= 0)
		return 0;
	if (last_move && clock() - last_move < (clock_t)(CLOCKS_PER_SEC / 7))
		return 1;                           /* still turning: wait */
	gi = next_wanted(&on_screen);
	if (gi < 0)
		return 0;
	build_cards(gi);
	k = gameui_slot_of(&ui, gi);
	if (k != -99)
		redraw_cards(0, gi);
	if (on_screen)
		sync_text(1);                       /* the "art n/7" badge */
	return 1;
}

/* ---------------------------------------------------------------- main ---- */
int main(int argc, char *argv[])
{
	short work_in[11], work_out[57];
	short d, msg[8], mx, my, mb, ks, kr, brk, ev, i;
	int busy = 0;

	(void)argc; (void)argv;
	if (appl_init() < 0)
		return 1;
	sbid = nf_id("STBOX");
	imgid = nf_id("PSIMG");
	find_games_path();

	vh = graf_handle(&d, &d, &d, &d);
	for (i = 0; i < 10; i++) work_in[i] = 1;
	work_in[10] = 2;
	v_opnvwk(work_in, &vh, work_out);
	vst_alignment(vh, 0, 5, &d, &d);            /* left / top text origin */
	apj_init(vh);                               /* theme + renderer, before any window */
	inf_load();
	ncache = inf_cache;
	apj_skin_prefer(inf_scale_v);
	apj_skin_load(vh, NULL);

	planes = apj_skin_planes();
	if (planes != 16 && planes != 32) {
		short ext[57];

		vq_extnd(vh, 1, ext);
		planes = ext[4];
	}
	if (planes != 16 && planes != 32) {
		form_alert(1, "[3][PSGAMES needs a 16 or 32 bit|screen.][ OK ]");
		v_clsvwk(vh);
		appl_exit();
		return 1;
	}

	memset(&ui, 0, sizeof(ui));
	ui.title_of = title_of;
	ui.art_of = art_of;
	ui.disks_of = disks_of;
	ui.heading = "Games";
	ui.count = s_count;
	ui.status = s_status;
	ui.busy = s_busy;
	ui.meta = s_meta;
	ui.empty = "";
	ui.hover = -1;
	ui.press = -1;
	for (i = 0; i < CACHE_MAX; i++)
		cache[i].game = -1;

	{
		short dx, dy, dw, dh, cx, cy, cw, ch;

		wind_get(0, WF_WORKXYWH, &dx, &dy, &dw, &dh);
		cw = (short)(dw - dw / 10);
		ch = (short)(dh - dh / 10);
		cx = (short)(dx + (dw - cw) / 2);
		cy = (short)(dy + (dh - ch) / 2);
		if (inf_w > 0 && inf_h > 0) {           /* the saved window, if it fits */
			cx = inf_x; cy = inf_y; cw = inf_w; ch = inf_h;
			if (cw > dw) cw = dw;
			if (ch > dh) ch = dh;
			if (cx < dx) cx = dx;
			if (cy < dy) cy = dy;
			if (cx + cw > dx + dw) cx = (short)(dx + dw - cw);
			if (cy + ch > dy + dh) cy = (short)(dy + dh - ch);
		}
		compute_min_window();
		if (cw < min_out_w) cw = min_out_w;
		if (ch < min_out_h) ch = min_out_h;
		win = wind_create(WIN_KIND, dx, dy, dw, dh);
		if (win < 0) {
			form_alert(1, "[3][No window left for PSGAMES.][ OK ]");
			v_clsvwk(vh);
			appl_exit();
			return 1;
		}
		wind_set_str(win, WF_NAME, "Atari ST Game Launcher");
		wind_open(win, cx, cy, cw, ch);
		wind_set(win, WF_WHEEL, 1, WHEEL_ARROWED, 0, 0);
		relayout();
	}
	cache_flush();
	arm_m1();
	sync_text(0);
	redraw_all();
	rescan_as(0);
	if (!folder[0])
	{
		/* first run: games-share itself, if it is there; else ask */
		if (root_exists() && folder_store(GAMES_ROOT)) {
			inf_save();
			rescan_as(1);
		} else
			pick_folder();
	}

	for (;;) {
		ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_KEYBD | MU_TIMER | MU_M1,
		                2, 1, 1,                /* up to 2 clicks: br = count */
		                m1flag, m1r.g_x, m1r.g_y, m1r.g_w, m1r.g_h,
		                0, 0, 0, 0, 0,
		                msg, busy ? 20UL : 1000UL,
		                &mx, &my, &mb, &ks, &kr, &brk);

		if (ev & MU_MESAG) {
			switch (msg[0]) {
				case WM_REDRAW: {
					GRECT r;

					r.g_x = msg[4]; r.g_y = msg[5]; r.g_w = msg[6]; r.g_h = msg[7];
					redraw(draw_all, &r);
					break;
				}
				case WM_TOPPED:
					wind_set(win, WF_TOP, 0, 0, 0, 0);
					break;
				case WM_MOVED:
					wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
					relayout();
					arm_m1();
					break;
				case WM_SIZED: {
					short w = msg[6], h = msg[7];

					if (w < min_out_w) w = min_out_w;
					if (h < min_out_h) h = min_out_h;
					wind_set(win, WF_CURRXYWH, msg[4], msg[5], w, h);
					relayout();
					arm_m1();
					sync_text(0);
					redraw_all();
					break;
				}
				case WM_FULLED: {
					short cx, cy, cw, ch;

					wind_get(win, WF_FULLXYWH, &cx, &cy, &cw, &ch);
					wind_set(win, WF_CURRXYWH, cx, cy, cw, ch);
					relayout();
					arm_m1();
					sync_text(0);
					redraw_all();
					break;
				}
				case WM_ARROWED:            /* the mouse wheel */
					switch (msg[4] & 15) {
						case WA_UPLINE: case WA_LFLINE: step(-1); break;
						case WA_DNLINE: case WA_RTLINE: step(1); break;
						case WA_UPPAGE: case WA_LFPAGE: step(-(2L * ui.sides + 1)); break;
						case WA_DNPAGE: case WA_RTPAGE: step(2L * ui.sides + 1); break;
					}
					break;
				case WM_CLOSED:
				case AP_TERM:
					goto out;
				case WM_ICONIFY:
				case WM_ALLICONIFY:
					iconified = 1;
					wind_set(win, WF_ICONIFY, msg[4], msg[5], msg[6], msg[7]);
					wind_get(win, WF_WORKXYWH, &wx, &wy, &ww, &wh);
					break;
				case WM_UNICONIFY:
					wind_set(win, WF_UNICONIFY, msg[4], msg[5], msg[6], msg[7]);
					iconified = 0;
					relayout();
					arm_m1();
					sync_text(0);
					redraw_all();
					break;
				case APJ_SKINCHG:           /* the desktop changed theme */
					apj_init(vh);
					apj_skin_reload(vh);
					compute_min_window();
					relayout();
					cache_flush();          /* the cards carry the colours */
					arm_m1();
					sync_text(0);
					redraw_all();
					break;
				case VA_START: {            /* opened again: come to the front */
					short reply[8];

					if (iconified) {
						wind_set(win, WF_UNICONIFY, -1, -1, -1, -1);
						iconified = 0;
						relayout();
						redraw_all();
					}
					wind_set(win, WF_TOP, 0, 0, 0, 0);
					reply[0] = 0x4738;      /* AV_STARTED */
					reply[1] = gl_apid; reply[2] = 0;
					reply[3] = msg[3]; reply[4] = msg[4];
					reply[5] = reply[6] = reply[7] = 0;
					appl_write(msg[1], 16, reply);
					break;
				}
			}
		}
		if ((ev & MU_M1) && !iconified)
			set_hover(mx, my);
		if ((ev & MU_BUTTON) && !iconified)
			click(mx, my, brk);
		if (ev & MU_KEYBD)
			if (key(kr, ks))
				goto out;
		busy = tick();
	}

out:
	inf_save();
	cache_flush();
	gl_free();
	apj_skin_free();
	wind_close(win);
	wind_delete(win);
	v_clsvwk(vh);
	appl_exit();
	return 0;
}
