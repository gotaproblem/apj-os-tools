/*
 * gameui.c - see gameui.h. Geometry is in POINTS through apj_skin_m(), so
 * one source serves the 100, 125 and 175 percent sheets.
 */

#include <stdio.h>
#include <string.h>

#include "gameui.h"

#define PAD		10	/* window inset, points            */
#define GAP		14	/* between cards                    */
#define STATH		16
#define BADGEH		16
#define RINGW		3	/* the centre card's accent frame   */
#define PLAYW		96
#define CHEVH		120	/* the chevrons' greatest height  */

#define M(pt)		apj_skin_m(pt)

/* card height per size class, percent of the centre card ... */
static const short pct[GU_NCLS]  = { 100, 74, 55, 41 };
/* ... and how far its middle sits below the centre card's, percent of
 * the centre card's height: the cards ride down an arc, which is what
 * makes a row of pictures read as a wheel */
static const short drop[GU_NCLS] = { 0, 4, 11, 20 };

/* ------------------------------------------------------------- text ---- */
enum { F_SMALL, F_BODY, F_TITLE };

static void ui_font(short vh, short kind)
{
	static const short ladder[3][3] =	/* columns: 100%, 125%, 175% */
	{
		{ 10, 11, 13 },		/* small */
		{ 11, 12, 15 },		/* body  */
		{ 13, 15, 20 }		/* title */
	};
	short sc = apj_skin_ok() ? apj_skin_scale() : 100;
	short col = (sc >= 175) ? 2 : ((sc >= 125) ? 1 : 0);
	short d;

	if (kind < 0 || kind > F_TITLE)
		kind = F_BODY;
	vst_point(vh, ladder[kind][col], &d, &d, &d, &d);
}

static short cellw(short vh)
{
	short a[10];

	vqt_attributes(vh, a);
	return a[8] > 0 ? a[8] : 8;
}

static short cellh(short vh)
{
	short a[10];

	vqt_attributes(vh, a);
	return a[9] > 0 ? a[9] : 16;
}

/* s cut to avail pixels of the current font, "..." on the end if cut */
static void fit_text(short vh, char *out, short outsz, const char *s, short avail)
{
	short cw = cellw(vh), max, len;

	if (!s)
		s = "";
	max = (short) (avail / cw);
	if (max > outsz - 1)
		max = (short) (outsz - 1);
	len = (short) strlen(s);
	if (len <= max)
	{
		strcpy(out, s);
		return;
	}
	if (max < 4)
	{
		out[0] = '\0';
		return;
	}
	memcpy(out, s, (size_t) (max - 3));
	strcpy(out + max - 3, "...");
}

static short text_w(short vh, const char *s)
{
	return (short) (cellw(vh) * (short) strlen(s));
}

/* ------------------------------------------------------------ helpers -- */
static int meets(const GRECT *c, short x, short y, short w, short h)
{
	return w > 0 && h > 0 &&
	       !(x >= c->g_x + c->g_w || x + w <= c->g_x ||
	         y >= c->g_y + c->g_h || y + h <= c->g_y);
}

static int vis(const GAMEUI *u, short x, short y, short w, short h)
{
	return meets(&u->clip, x, y, w, h);
}

static void fill_clip(GAMEUI *u, short vh, short x, short y, short w, short h, short pen)
{
	short x1 = (short) (x + w), y1 = (short) (y + h);

	if (x < u->clip.g_x) x = u->clip.g_x;
	if (y < u->clip.g_y) y = u->clip.g_y;
	if (x1 > u->clip.g_x + u->clip.g_w) x1 = (short) (u->clip.g_x + u->clip.g_w);
	if (y1 > u->clip.g_y + u->clip.g_h) y1 = (short) (u->clip.g_y + u->clip.g_h);
	if (x1 > x && y1 > y)
		apj_fill(vh, x, y, (short) (x1 - x), (short) (y1 - y), pen);
}

static void add(GAMEUI *u, short id, short x, short y, short w, short h)
{
	if (u->nlay >= GAMEUI_MAXLAY - 1 || w <= 0 || h <= 0)
		return;
	u->lay[u->nlay].id = id;
	u->lay[u->nlay].x = x;
	u->lay[u->nlay].y = y;
	u->lay[u->nlay].w = w;
	u->lay[u->nlay].h = h;
	u->nlay++;
	u->lay[u->nlay].id = -1;
}

static const APJ_LAY *find(GAMEUI *u, short id)
{
	return apj_lay_find(u->lay, u->nlay, id);
}

static short absk(short k)
{
	return (short) (k < 0 ? -k : k);
}

/* ------------------------------------------------------------- layout -- */
static void measure(short vh, short *sh, short *bw, short *bh, short *th_,
                    short *tw, short *th)
{
	ui_font(vh, F_SMALL);
	*sh = cellh(vh);
	ui_font(vh, F_BODY);
	*bw = cellw(vh);
	*bh = cellh(vh);
	ui_font(vh, F_TITLE);
	*th_ = cellh(vh);
	if (apj_skin_ok())
	{
		*tw = apj_skin_tilew();
		*th = apj_skin_tileh();
	}
	else
	{
		*tw = (short) (*bw * 4);
		*th = (short) (*bh + 6);
	}
	if (*th < *bh + M(6))
		*th = (short) (*bh + M(6));
}

static short band_h(short th)  { return (short) (th + 2 * M(PAD)); }
static short stat_h(short sh)  { short h = (short) (sh + M(8)); return h < M(STATH) ? M(STATH) : h; }
static short info_h(short sh, short th_, short th)
{
	return (short) (M(6) + th_ + M(4) + sh + M(2) + sh + M(10) + th + M(PAD));
}

static void size_cards(GAMEUI *u, short hc)
{
	short c;

	for (c = 0; c < GU_NCLS; c++)
	{
		u->cardh[c] = (short) ((long) hc * pct[c] / 100);
		u->cardw[c] = (short) (((long) u->cardh[c] * 3 / 4) & ~15);
		if (u->cardh[c] < 16 || u->cardw[c] < 16)
			u->cardw[c] = u->cardh[c] = 0;
	}
}

static long row_w(GAMEUI *u, short sides)
{
	long w = u->cardw[0];
	short c;

	for (c = 1; c <= sides; c++)
	{
		if (u->cardw[c] <= 0)
			return 0x7fffL;		/* a card that cannot exist   */
		w += 2L * (u->cardw[c] + M(GAP));
	}
	return w;
}

void gameui_layout(GAMEUI *u, short vh, short wx, short wy, short ww, short wh)
{
	short pad = M(PAD), sh, bw, bh, th_, tw, th, k, hc, minhc, avail;
	short x, cy, playw;

	measure(vh, &sh, &bw, &bh, &th_, &tw, &th);

	u->work.g_x = wx; u->work.g_y = wy;
	u->work.g_w = ww; u->work.g_h = wh;
	u->clip = u->work;
	u->nlay = 0;
	u->lay[0].id = -1;

	/* band */
	u->band.g_x = wx; u->band.g_y = wy;
	u->band.g_w = ww; u->band.g_h = band_h(th);
	x = (short) (wx + ww - pad - tw);
	add(u, W_RESCAN, x, (short) (wy + pad), tw, th);
	x = (short) (x - M(4) - tw);
	add(u, W_FOLDER, x, (short) (wy + pad), tw, th);

	/* status strip */
	u->stat.g_x = wx; u->stat.g_w = ww;
	u->stat.g_h = stat_h(sh);
	u->stat.g_y = (short) (wy + wh - u->stat.g_h);

	/* info */
	u->info.g_x = wx; u->info.g_w = ww;
	u->info.g_h = info_h(sh, th_, th);
	u->info.g_y = (short) (u->stat.g_y - u->info.g_h);
	ui_font(vh, F_BODY);
	playw = M(PLAYW);
	if (playw < text_w(vh, "Play") + M(24))
		playw = (short) (text_w(vh, "Play") + M(24));
	add(u, W_PLAY, (short) (wx + (ww - playw) / 2),
	    (short) (u->info.g_y + u->info.g_h - pad - th), playw, th);

	/* the stage, and the wheel on it */
	u->stage.g_x = wx;
	u->stage.g_y = (short) (wy + u->band.g_h);
	u->stage.g_w = ww;
	u->stage.g_h = (short) (u->info.g_y - u->stage.g_y);
	if (u->stage.g_h < 0)
		u->stage.g_h = 0;

	memset(u->card, 0, sizeof(u->card));
	hc = (short) ((long) u->stage.g_h * 86 / 100);
	minhc = (short) ((long) u->stage.g_h * 45 / 100);
	/* the chevrons sit at the stage's ends, vertically centred on it: big
	 * - four tenths of the stage's height, up to CHEVH points - with a
	 * margin round each so they are easy to hit. The wheel gets what is
	 * left between them. */
	{
		short ch_ = (short) ((long) u->stage.g_h * 40 / 100);
		short cw_, hit_m = M(8);

		if (ch_ > M(CHEVH))
			ch_ = M(CHEVH);
		cw_ = (short) ((long) ch_ * 45 / 100);
		if (ch_ >= M(24) && cw_ >= 8)
		{
			short ay = (short) (u->stage.g_y + (u->stage.g_h - ch_) / 2 - hit_m);

			add(u, W_LEFT, (short) (wx + pad), ay,
			    (short) (cw_ + 2 * hit_m), (short) (ch_ + 2 * hit_m));
			add(u, W_RIGHT, (short) (wx + ww - pad - cw_ - 2 * hit_m), ay,
			    (short) (cw_ + 2 * hit_m), (short) (ch_ + 2 * hit_m));
			avail = (short) (ww - 2 * pad - 2 * (cw_ + 2 * hit_m + M(GAP)));
		}
		else
			avail = (short) (ww - 2 * pad);
	}
	u->sides = GU_SIDES;
	size_cards(u, hc);
	while (hc > 0)
	{
		long need = row_w(u, u->sides);

		if (need <= avail)
			break;
		if (hc > minhc && hc > 16)
			hc = (short) (hc - (hc / 20 > 1 ? hc / 20 : 1));
		else if (u->sides > 0)
			u->sides--;
		else if (hc > 16)
			hc = (short) (hc - (hc / 20 > 1 ? hc / 20 : 1));
		else
			hc = 0;
		size_cards(u, hc);
	}
	if (hc <= 0 || u->cardw[0] <= 0)
	{
		size_cards(u, 0);
		u->sides = 0;
		return;
	}

	cy = (short) (u->stage.g_y + u->stage.g_h / 2);
	x = (short) (wx + (ww - u->cardw[0]) / 2);
	for (k = 0; k <= u->sides; k++)
	{
		GRECT *r = &u->card[GU_SIDES + k], *l = &u->card[GU_SIDES - k];

		r->g_w = u->cardw[k];
		r->g_h = u->cardh[k];
		r->g_y = (short) (cy + (long) hc * drop[k] / 100 - u->cardh[k] / 2);
		*l = *r;
		if (k == 0)
			r->g_x = x;
		else
		{
			GRECT *rin = &u->card[GU_SIDES + k - 1], *lin = &u->card[GU_SIDES - k + 1];

			r->g_x = (short) (rin->g_x + rin->g_w + M(GAP));
			l->g_x = (short) (lin->g_x - M(GAP) - u->cardw[k]);
		}
	}
	/* hit order: the centre first, the cards never overlap anyway */
	for (k = 0; k <= u->sides; k++)
	{
		GRECT *r = &u->card[GU_SIDES + k];

		add(u, (short) (W_CARD + GU_SIDES + k), r->g_x, r->g_y, r->g_w, r->g_h);
		if (k)
		{
			r = &u->card[GU_SIDES - k];
			add(u, (short) (W_CARD + GU_SIDES - k), r->g_x, r->g_y, r->g_w, r->g_h);
		}
	}
}

void gameui_minsize(short vh, short *w, short *h)
{
	short sh, bw, bh, th_, tw, th;

	measure(vh, &sh, &bw, &bh, &th_, &tw, &th);
	/* room for the centre card and one each side at a useful size */
	*w = (short) (2 * M(PAD) + bw * 24 + 2 * tw);
	if (*w < M(520))
		*w = M(520);
	*h = (short) (band_h(th) + info_h(sh, th_, th) + stat_h(sh) + M(220));
}

/* -------------------------------------------------------------- wheel -- */
long gameui_game_at(const GAMEUI *u, short k)
{
	long i;

	if (u->n <= 0 || absk(k) > u->sides)
		return -1;
	if (u->n > 2L * u->sides)		/* enough to go round: wrap */
	{
		i = (u->sel + k) % u->n;
		return i < 0 ? i + u->n : i;
	}
	i = u->sel + k;
	return (i >= 0 && i < u->n) ? i : -1;
}

short gameui_slot_of(const GAMEUI *u, long i)
{
	short k;

	for (k = (short) -u->sides; k <= u->sides; k++)
		if (gameui_game_at(u, k) == i)
			return k;
	return -99;
}

/* an MFDB onto the screen, cut to the redraw clip by hand so the copy is
 * right whatever the VDI does with clipping on a raster op */
static void blit_card(GAMEUI *u, short vh, const MFDB *m, const GRECT *r)
{
	MFDB src, scr;
	short pxy[8], x0, y0, x1, y1;

	x0 = r->g_x > u->clip.g_x ? r->g_x : u->clip.g_x;
	y0 = r->g_y > u->clip.g_y ? r->g_y : u->clip.g_y;
	x1 = (short) (r->g_x + r->g_w < u->clip.g_x + u->clip.g_w ? r->g_x + r->g_w : u->clip.g_x + u->clip.g_w);
	y1 = (short) (r->g_y + r->g_h < u->clip.g_y + u->clip.g_h ? r->g_y + r->g_h : u->clip.g_y + u->clip.g_h);
	if (x1 <= x0 || y1 <= y0)
		return;
	src = *m;
	scr.fd_addr = NULL;
	pxy[0] = (short) (x0 - r->g_x);
	pxy[1] = (short) (y0 - r->g_y);
	pxy[2] = (short) (x1 - 1 - r->g_x);
	pxy[3] = (short) (y1 - 1 - r->g_y);
	pxy[4] = x0;
	pxy[5] = y0;
	pxy[6] = (short) (x1 - 1);
	pxy[7] = (short) (y1 - 1);
	vro_cpyfm(vh, S_ONLY, pxy, &src, &scr);
}

/* a card with no picture: the sheet's inset surface and the title on it */
static void blank_card(GAMEUI *u, short vh, short k, long g, const GRECT *r)
{
	const char *t = u->title_of ? u->title_of(u->ctx, g) : "";
	short cw, ch, inset = M(8), maxc, lines = 0, ty, i;
	char line[4][48];

	if (apj_skin_ok())
		apj_skin_9(vh, APJ_RG_GROUP, 0, r->g_x, r->g_y, r->g_w, r->g_h);
	else
		apj_box(vh, r->g_x, r->g_y, r->g_w, r->g_h, apj_pen(APJ_R_PAPER), apj_pen(APJ_R_BORDER));
	if (k == 0)
	{
		short rw = M(RINGW), pen = apj_skin_pen(APJ_R_ACCENT);

		fill_clip(u, vh, r->g_x, r->g_y, r->g_w, rw, pen);
		fill_clip(u, vh, r->g_x, (short) (r->g_y + r->g_h - rw), r->g_w, rw, pen);
		fill_clip(u, vh, r->g_x, r->g_y, rw, r->g_h, pen);
		fill_clip(u, vh, (short) (r->g_x + r->g_w - rw), r->g_y, rw, r->g_h, pen);
	}

	ui_font(vh, k == 0 ? F_TITLE : (absk(k) == 1 ? F_BODY : F_SMALL));
	cw = cellw(vh);
	ch = cellh(vh);
	maxc = (short) ((r->g_w - 2 * inset) / cw);
	if (maxc > 47)
		maxc = 47;
	if (maxc < 3 || r->g_h < ch + 2 * inset)
		return;

	/* word wrap, at most four lines and as many as fit */
	while (*t && lines < 4 && (lines + 1) * ch <= r->g_h - 2 * inset)
	{
		short n = (short) strlen(t), cut = n;

		while (*t == ' ')
			t++, n--;
		if (n <= 0)
			break;
		if (n > maxc)
		{
			cut = maxc;
			while (cut > 0 && t[cut] != ' ')
				cut--;
			if (cut == 0)
				cut = maxc;
		}
		else
			cut = n;
		if (lines == 3 || (lines + 2) * ch > r->g_h - 2 * inset)
		{
			if (n > cut)		/* last line that fits: say it goes on */
			{
				fit_text(vh, line[lines], (short) sizeof(line[0]), t, (short) (maxc * cw));
				lines++;
				break;
			}
		}
		memcpy(line[lines], t, (size_t) cut);
		line[lines][cut] = '\0';
		while (cut > 0 && line[lines][cut - 1] == ' ')
			line[lines][--cut] = '\0';
		lines++;
		t += cut;
	}
	ty = (short) (r->g_y + (r->g_h - lines * ch) / 2);
	for (i = 0; i < lines; i++)
		apj_skin_text(vh, (short) (r->g_x + (r->g_w - text_w(vh, line[i])) / 2),
		              (short) (ty + i * ch),
		              apj_skin_pen(k == 0 ? APJ_R_TEXT : APJ_X_MUTED), line[i]);
}

/*
 * "3 disks" in a badge at the card's bottom right - accent for a whole
 * set, warning colour ("2/3 disks") when some are missing. Drawn over
 * the card after it, so only multi-disk cards cost the extra blit.
 */
static void disk_badge(GAMEUI *u, short vh, const GRECT *r, short k, long g)
{
	short d, have = 0, w, h, x, y, m, ch;
	char t[24];

	if (!u->disks_of)
		return;
	d = u->disks_of(u->ctx, g, &have);
	if (d <= 1)
		return;
	if (have > 0 && have < d)
		sprintf(t, "%d/%d disks", (int) have, (int) d);
	else
		sprintf(t, "%d disks", (int) d);
	ui_font(vh, k == 0 ? F_BODY : F_SMALL);
	ch = cellh(vh);
	m = (short) (M(6) + (k == 0 ? M(RINGW) : 0));
	w = (short) (text_w(vh, t) + M(12));
	h = (short) (ch + M(4));
	if (w > r->g_w - 2 * m || h > r->g_h - 2 * m)
		return;
	x = (short) (r->g_x + r->g_w - m - w);
	y = (short) (r->g_y + r->g_h - m - h);
	if (apj_skin_ok())
		apj_skin_9(vh, APJ_RG_BADGE, have < d ? APJ_BG_WARN : APJ_BG_ACCENT, x, y, w, h);
	else
		apj_box(vh, x, y, w, h, apj_pen(APJ_R_ACCENT), apj_pen(APJ_R_BORDER));
	apj_skin_text(vh, (short) (x + M(6)), (short) (y + (h - ch) / 2),
	              apj_skin_pen(have < d ? APJ_R_TEXT : (apj_skin_ok() ? APJ_X_ACCENT_INK : APJ_R_SELFG)), t);
}

void gameui_draw_card(GAMEUI *u, short vh, short k)
{
	const GRECT *r;
	const MFDB *m;
	long g;

	if (absk(k) > u->sides)
		return;
	r = &u->card[GU_SIDES + k];
	if (!vis(u, r->g_x, r->g_y, r->g_w, r->g_h))
		return;
	g = gameui_game_at(u, k);
	if (g < 0)
	{
		fill_clip(u, vh, r->g_x, r->g_y, r->g_w, r->g_h, apj_skin_pen(APJ_R_PANEL));
		return;
	}
	m = u->art_of ? u->art_of(u->ctx, g, absk(k)) : NULL;
	if (m && m->fd_addr && m->fd_w == r->g_w && m->fd_h == r->g_h)
		blit_card(u, vh, m, r);
	else
		blank_card(u, vh, k, g, r);
	disk_badge(u, vh, r, k, g);
}

/*
 * A chevron, < or >, drawn as one filled polygon (fVDI fills it host-side)
 * inside the widget's box less its hit margin: a bold stroke, a third of
 * nearly half its width, in the text colour - the accent under the pointer, the deep
 * accent while held. The box is cleared first, so it repaints alone for a
 * hover.
 */
static void draw_arrow(GAMEUI *u, short vh, short id)
{
	const APJ_LAY *l = find(u, id);
	short m = M(8), x, y, w, h, t, pen, xy[12], i;
	int left = id == W_LEFT;

	if (!l || u->n <= 0 || !vis(u, l->x, l->y, l->w, l->h))
		return;
	fill_clip(u, vh, l->x, l->y, l->w, l->h, apj_skin_pen(APJ_R_PANEL));
	x = (short) (l->x + m);
	y = (short) (l->y + m);
	w = (short) (l->w - 2 * m);
	h = (short) (l->h - 2 * m);
	t = (short) (w * 44 / 100);
	if (t < 2)
		t = 2;
	/* "<": top arm, inner apex, bottom arm, outer apex */
	xy[0]  = (short) (x + w - t); xy[1]  = y;
	xy[2]  = (short) (x + w);     xy[3]  = y;
	xy[4]  = (short) (x + t);     xy[5]  = (short) (y + h / 2);
	xy[6]  = (short) (x + w);     xy[7]  = (short) (y + h - 1);
	xy[8]  = (short) (x + w - t); xy[9]  = (short) (y + h - 1);
	xy[10] = x;                   xy[11] = (short) (y + h / 2);
	if (!left)			/* ">": the same, mirrored */
		for (i = 0; i < 12; i += 2)
			xy[i] = (short) (2 * x + w - xy[i]);

	if (u->press == id)
		pen = apj_skin_pen(apj_skin_ok() ? APJ_X_ACCENT_DEEP : APJ_R_ACCENT);
	else if (u->hover == id)
		pen = apj_skin_pen(APJ_R_ACCENT);
	else
		pen = apj_skin_pen(APJ_R_TEXT);
	vswr_mode(vh, MD_REPLACE);
	vsf_interior(vh, FIS_SOLID);
	vsf_perimeter(vh, 0);
	vsf_color(vh, pen);
	v_fillarea(vh, 6, xy);
}

static void draw_stage(GAMEUI *u, short vh)
{
	short k;

	if (!vis(u, u->stage.g_x, u->stage.g_y, u->stage.g_w, u->stage.g_h))
		return;
	/* the ground between the cards: fill around them, never under them */
	{
		short top = u->stage.g_y, bot = (short) (u->stage.g_y + u->stage.g_h);
		short pen = apj_skin_pen(APJ_R_PANEL);

		if (u->sides < 0 || u->cardw[0] <= 0 || u->n <= 0)
			fill_clip(u, vh, u->stage.g_x, top, u->stage.g_w, u->stage.g_h, pen);
		else
		{
			for (k = (short) -u->sides; k <= u->sides; k++)
			{
				const GRECT *r = &u->card[GU_SIDES + k];
				short left = k == -u->sides ? u->stage.g_x
				             : (short) (u->card[GU_SIDES + k - 1].g_x + u->card[GU_SIDES + k - 1].g_w);

				/* the gap to the left of this card, full height */
				fill_clip(u, vh, left, top, (short) (r->g_x - left), (short) (bot - top), pen);
				/* above and below it */
				fill_clip(u, vh, r->g_x, top, r->g_w, (short) (r->g_y - top), pen);
				fill_clip(u, vh, r->g_x, (short) (r->g_y + r->g_h), r->g_w,
				          (short) (bot - r->g_y - r->g_h), pen);
			}
			{
				const GRECT *r = &u->card[GU_SIDES + u->sides];
				short right = (short) (r->g_x + r->g_w);

				fill_clip(u, vh, right, top, (short) (u->stage.g_x + u->stage.g_w - right),
				          (short) (bot - top), pen);
			}
		}
	}
	if (u->n <= 0)
	{
		char fit[96];

		ui_font(vh, F_BODY);
		fit_text(vh, fit, (short) sizeof(fit), u->empty ? u->empty : "",
		         (short) (u->stage.g_w - 2 * M(PAD)));
		if (fit[0])
			apj_skin_text(vh, (short) (u->stage.g_x + (u->stage.g_w - text_w(vh, fit)) / 2),
			              (short) (u->stage.g_y + (u->stage.g_h - cellh(vh)) / 2),
			              apj_skin_pen(APJ_X_MUTED), fit);
		return;
	}
	for (k = (short) -u->sides; k <= u->sides; k++)
		gameui_draw_card(u, vh, k);
	draw_arrow(u, vh, W_LEFT);
	draw_arrow(u, vh, W_RIGHT);
}

/* --------------------------------------------------------- the band ---- */
static short state_of(GAMEUI *u, short id)
{
	if (u->press == id)
		return APJ_ST_PRESS;
	if (u->hover == id)
		return APJ_ST_HOVER;
	return APJ_ST_NORM;
}

static void tile_at(GAMEUI *u, short vh, short id, short glyph, const char *fallback)
{
	const APJ_LAY *l = find(u, id);
	short st;

	if (!l || !vis(u, l->x, l->y, l->w, l->h))
		return;
	st = state_of(u, id);
	if (apj_skin_ok() && apj_skin_has_tile(glyph))
	{
		apj_skin_tile(vh, glyph, st, l->x, l->y);
		return;
	}
	if (apj_skin_ok())
	{
		fill_clip(u, vh, l->x, l->y, l->w, l->h, apj_skin_pen(APJ_R_PANEL));
		apj_skin_9(vh, APJ_RG_BTN, st, l->x, l->y, l->w, l->h);
	}
	else
		apj_button(vh, l->x, l->y, l->w, l->h, "", st == APJ_ST_PRESS, 0);
	ui_font(vh, F_BODY);
	apj_skin_text(vh, (short) (l->x + (l->w - text_w(vh, fallback)) / 2),
	              (short) (l->y + (l->h - cellh(vh)) / 2),
	              apj_skin_pen(APJ_R_TEXT), fallback);
}

void gameui_draw_band(GAMEUI *u, short vh)
{
	const APJ_LAY *lf = find(u, W_FOLDER);
	short x, right, ch, cw, bh;
	char fit[96];

	if (!vis(u, u->band.g_x, u->band.g_y, u->band.g_w, u->band.g_h))
		return;
	fill_clip(u, vh, u->band.g_x, u->band.g_y, u->band.g_w, u->band.g_h, apj_skin_pen(APJ_R_PANEL));
	fill_clip(u, vh, u->band.g_x, (short) (u->band.g_y + u->band.g_h - 1), u->band.g_w, 1,
	          apj_skin_pen(APJ_R_BORDER));

	right = (short) ((lf ? lf->x : u->band.g_x + u->band.g_w) - M(PAD));
	x = (short) (u->band.g_x + M(PAD));

	ui_font(vh, F_TITLE);
	ch = cellh(vh);
	fit_text(vh, fit, (short) sizeof(fit), u->heading, (short) (right - x));
	if (fit[0])
	{
		apj_skin_text(vh, x, (short) (u->band.g_y + (u->band.g_h - ch) / 2),
		              apj_skin_pen(APJ_R_TEXT), fit);
		x = (short) (x + text_w(vh, fit) + M(12));
	}

	ui_font(vh, F_SMALL);
	ch = cellh(vh);
	cw = cellw(vh);
	bh = M(BADGEH);
	if (bh < ch + M(2))
		bh = (short) (ch + M(2));
	if (u->count && u->count[0] && right - x > M(12) + 4 * cw)
	{
		short w;

		fit_text(vh, fit, (short) sizeof(fit), u->count, (short) (right - x - M(12)));
		w = (short) (text_w(vh, fit) + M(12));
		if (fit[0])
		{
			short by = (short) (u->band.g_y + (u->band.g_h - bh) / 2);

			if (apj_skin_ok())
				apj_skin_9(vh, APJ_RG_BADGE, APJ_BG_PLAIN, x, by, w, bh);
			apj_skin_text(vh, (short) (x + M(6)), (short) (by + (bh - ch) / 2),
			              apj_skin_pen(APJ_X_MUTED), fit);
		}
	}

	tile_at(u, vh, W_FOLDER, APJ_G_OPEN, "...");
	tile_at(u, vh, W_RESCAN, APJ_G_RELOAD, "R");
}

/* --------------------------------------------------------- the info ---- */
static void centred(GAMEUI *u, short vh, short y, short pen, const char *s)
{
	char fit[128];

	fit_text(vh, fit, (short) sizeof(fit), s, (short) (u->info.g_w - 2 * M(PAD)));
	if (fit[0])
		apj_skin_text(vh, (short) (u->info.g_x + (u->info.g_w - text_w(vh, fit)) / 2),
		              y, pen, fit);
}

static void draw_play(GAMEUI *u, short vh)
{
	const APJ_LAY *l = find(u, W_PLAY);
	short st, pen;

	if (!l || !vis(u, l->x, l->y, l->w, l->h))
		return;
	st = state_of(u, W_PLAY);
	pen = apj_skin_pen(u->n > 0 ? APJ_R_TEXT : APJ_R_DISABLED);
	if (apj_skin_ok())
	{
		fill_clip(u, vh, l->x, l->y, l->w, l->h, apj_skin_pen(APJ_R_PANEL));
		apj_skin_9(vh, APJ_RG_BTN, st, l->x, l->y, l->w, l->h);
	}
	else
		apj_button(vh, l->x, l->y, l->w, l->h, "", st == APJ_ST_PRESS, 1);
	ui_font(vh, F_BODY);
	apj_skin_text(vh, (short) (l->x + (l->w - text_w(vh, "Play")) / 2),
	              (short) (l->y + (l->h - cellh(vh)) / 2), pen, "Play");
}

void gameui_draw_info(GAMEUI *u, short vh)
{
	const APJ_LAY *l = find(u, W_PLAY);
	short y, sh;

	if (!vis(u, u->info.g_x, u->info.g_y, u->info.g_w, u->info.g_h))
		return;
	/* everything but the button: the strings are drawn transparently */
	fill_clip(u, vh, u->info.g_x, u->info.g_y, u->info.g_w,
	          (short) ((l ? l->y : u->info.g_y + u->info.g_h) - u->info.g_y),
	          apj_skin_pen(APJ_R_PANEL));
	if (l)
	{
		fill_clip(u, vh, u->info.g_x, l->y, (short) (l->x - u->info.g_x), l->h,
		          apj_skin_pen(APJ_R_PANEL));
		fill_clip(u, vh, (short) (l->x + l->w), l->y,
		          (short) (u->info.g_x + u->info.g_w - l->x - l->w), l->h,
		          apj_skin_pen(APJ_R_PANEL));
		fill_clip(u, vh, u->info.g_x, (short) (l->y + l->h), u->info.g_w,
		          (short) (u->info.g_y + u->info.g_h - l->y - l->h),
		          apj_skin_pen(APJ_R_PANEL));
	}

	y = (short) (u->info.g_y + M(6));
	ui_font(vh, F_TITLE);
	if (u->title)
		centred(u, vh, y, apj_skin_pen(APJ_R_TEXT), u->title);
	y = (short) (y + cellh(vh) + M(4));
	ui_font(vh, F_SMALL);
	sh = cellh(vh);
	if (u->sub)
		centred(u, vh, y, apj_skin_pen(APJ_X_MUTED), u->sub);
	y = (short) (y + sh + M(2));
	if (u->meta)
		centred(u, vh, y, apj_skin_pen(APJ_X_MUTED), u->meta);
	draw_play(u, vh);
}

/* ------------------------------------------------------- the status ---- */
void gameui_draw_status(GAMEUI *u, short vh)
{
	GRECT *s = &u->stat;
	short ch, cw, rx, bh, by;
	char fit[160];

	if (!vis(u, s->g_x, s->g_y, s->g_w, s->g_h))
		return;
	fill_clip(u, vh, s->g_x, s->g_y, s->g_w, s->g_h, apj_skin_pen(APJ_R_PANEL));
	fill_clip(u, vh, s->g_x, s->g_y, s->g_w, 1, apj_skin_pen(APJ_R_BORDER));
	ui_font(vh, F_SMALL);
	ch = cellh(vh);
	cw = cellw(vh);
	rx = (short) (s->g_x + s->g_w - M(PAD));
	bh = (short) (s->g_h - M(4));
	by = (short) (s->g_y + (s->g_h - bh) / 2);
	if (u->busy && u->busy[0])
	{
		short w;

		fit_text(vh, fit, (short) sizeof(fit), u->busy, (short) (s->g_w / 3));
		w = (short) (text_w(vh, fit) + M(12));
		if (fit[0])
		{
			rx = (short) (rx - w);
			if (apj_skin_ok())
				apj_skin_9(vh, APJ_RG_BADGE, APJ_BG_ACCENT, rx, by, w, bh);
			apj_skin_text(vh, (short) (rx + M(6)), (short) (by + (bh - ch) / 2),
			              apj_skin_pen(apj_skin_ok() ? APJ_X_ACCENT_INK : APJ_R_TEXT), fit);
			rx = (short) (rx - M(6));
		}
	}
	if (u->status && u->status[0] && rx - s->g_x - M(PAD) > 4 * cw)
	{
		fit_text(vh, fit, (short) sizeof(fit), u->status, (short) (rx - s->g_x - M(PAD)));
		apj_skin_text(vh, (short) (s->g_x + M(PAD)), (short) (s->g_y + (s->g_h - ch) / 2),
		              apj_skin_pen(APJ_X_MUTED), fit);
	}
}

/* ------------------------------------------------------------ whole ---- */
void gameui_draw_widget(GAMEUI *u, short vh, short id)
{
	if (id == W_PLAY)
		draw_play(u, vh);
	else if (id == W_FOLDER)
		tile_at(u, vh, W_FOLDER, APJ_G_OPEN, "...");
	else if (id == W_RESCAN)
		tile_at(u, vh, W_RESCAN, APJ_G_RELOAD, "R");
	else if (id == W_LEFT || id == W_RIGHT)
		draw_arrow(u, vh, id);
	else if (id >= W_CARD && id < W_CARD + GU_NCARD)
		gameui_draw_card(u, vh, (short) (id - W_CARD - GU_SIDES));
}

void gameui_draw_clip(GAMEUI *u, short vh, const GRECT *clip)
{
	GRECT old = u->clip;

	u->clip = *clip;
	gameui_draw_band(u, vh);
	draw_stage(u, vh);
	gameui_draw_info(u, vh);
	gameui_draw_status(u, vh);
	/* anything the parts leave (a window narrower than the layout) */
	u->clip = old;
}

short gameui_hit(GAMEUI *u, short mx, short my)
{
	return apj_lay_hit(u->lay, u->nlay, mx, my);
}

void gameui_widget_rect(GAMEUI *u, short id, GRECT *r)
{
	const APJ_LAY *l = id >= 0 ? find(u, id) : NULL;

	if (l)
	{
		r->g_x = l->x; r->g_y = l->y; r->g_w = l->w; r->g_h = l->h;
	}
	else
		r->g_x = r->g_y = r->g_w = r->g_h = 0;
}

short gameui_ringw(void)
{
	return M(RINGW);
}
