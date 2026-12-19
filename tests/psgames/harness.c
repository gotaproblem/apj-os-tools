/*
 * tests/psgames/harness.c - build APJSKIN, PSGAMES's drawing and its game
 * library on the host and check them: every blit, every text extent,
 * nothing outside the window, no gap in the stage left unpainted, the
 * cost of one step of the wheel, and the library's scan, title cleaning,
 * art lookup and picture code.
 *
 *   ./harness <file.SKN> <out.ppm> <scratch dir>   -> 0 ok, 1 a check failed
 */
#define APJGUI_IMPL

#include "../stubvdi.h"
#include "../../psgames/gameui.h"
#include "../../psgames/gamelib.h"

#include <sys/stat.h>
#include <unistd.h>

#define NG	40		/* fake games */

static const char *NAMES[NG] = {
	"Turrican II", "Xenon 2 Megablast", "Defender", "Jim Power in Mutant Planet",
	"Wrath of the Demon", "Shadow of the Beast II", "Robocop 2", "Risky Woods",
	"Chaos Strikes Back", "Dungeon Master", "Populous", "Rainbow Islands",
	"Gauntlet II", "Sensible Soccer", "Dark Side of the Spoon", "Captain Blood",
	"Starglider", "Carrier Command", "Midwinter", "Speedball 2",
	"Lotus Esprit Turbo Challenge", "Oids", "Llamatron", "Bubble Bobble",
	"Arkanoid", "Barbarian", "Bomb Jack", "Ghosts n Goblins", "Kick Off 2",
	"Lemmings", "Elite", "Frontier Elite II", "Stunt Car Racer", "Super Sprint",
	"The Sentinel", "Virus", "Wings of Death", "Zak McKracken and the Alien Mindbenders",
	"A title so long that no card at any size could ever show all of it in one go",
	"Z"
};

/* per game: the four cards in screen format, or none */
static MFDB art[NG][GU_NCLS];
static int  has_art[NG];
static long panel_rgb;
static int  all_art = 0;	/* 1: every game has a picture */

static const char *title_of(void *c, long i) { (void) c; return NAMES[i % NG]; }

static int with_disks = 1;

static short disks_of(void *c, long i, short *have)
{
	(void) c;
	i %= NG;
	if (!with_disks || i % 4 != 1)
	{
		*have = 1;
		return 1;
	}
	*have = (short) (i % 8 == 1 ? 2 : 3);
	return 3;
}

static const MFDB *art_of(void *c, long i, short cls)
{
	(void) c;
	i %= NG;
	if (!has_art[i] || !art[i][cls].fd_addr)
		return NULL;
	return &art[i][cls];
}

static void free_art(void)
{
	int i, c;

	for (i = 0; i < NG; i++)
		for (c = 0; c < GU_NCLS; c++)
		{
			free(art[i][c].fd_addr);
			art[i][c].fd_addr = NULL;
		}
}

/* a picture per game: box art shape, or an ST screen for every 5th */
static void make_art(GAMEUI *u)
{
	int i, c;

	free_art();
	for (i = 0; i < NG; i++)
	{
		int sw = (i % 5 == 4) ? 320 : 300 + i * 7, sh = (i % 5 == 4) ? 200 : 420 + i * 3;
		int aspect = (i % 5 == 4) ? 120 : 100, x, y;
		unsigned char *src, *c0 = NULL;
		int c0w = 0, c0h = 0;

		has_art[i] = all_art || (i % 3 != 2);	/* every third has none */
		if (!has_art[i])
			continue;
		src = (unsigned char *) malloc((size_t) sw * sh * 3);
		for (y = 0; y < sh; y++)
			for (x = 0; x < sw; x++)
			{
				unsigned char *p = src + ((long) y * sw + x) * 3;
				p[0] = (unsigned char) (i * 37 + x);
				p[1] = (unsigned char) (y);
				p[2] = (unsigned char) (200 - i * 3);	/* never the sentinel */
			}
		for (c = 0; c < GU_NCLS; c++)
		{
			int cw = u->cardw[c], ch = u->cardh[c], fw, fh, in = c ? 0 : gameui_ringw();
			unsigned char *pic;

			if (cw <= 0 || ch <= 0)
				continue;
			gl_fit_size(sw, sh, aspect, cw - 2 * in, ch - 2 * in, &fw, &fh);
			pic = (unsigned char *) malloc((size_t) fw * fh * 3);
			if (c == 0)
			{
				gl_scale(src, sw, sh, pic, fw, fh);
				c0 = pic; c0w = fw; c0h = fh;
			}
			else
				gl_scale(c0, c0w, c0h, pic, fw, fh);
			art[i][c].fd_addr = malloc((size_t) cw * ch * 4);
			art[i][c].fd_w = (short) cw;
			art[i][c].fd_h = (short) ch;
			art[i][c].fd_wdwidth = (short) (cw / 16);
			art[i][c].fd_stand = 0;
			art[i][c].fd_nplanes = 32;
			gl_card(art[i][c].fd_addr, cw, ch, 32, panel_rgb, pic, fw, fh,
			        c == 0 ? apj_skin_rgb(APJ_R_ACCENT) : -1L, gameui_ringw());
			if (c)
				free(pic);
		}
		free(c0);
		free(src);
	}
}

static int inside(short x, short y, short w, short h, const GRECT *r)
{
	return x >= r->g_x && y >= r->g_y && x + w <= r->g_x + r->g_w && y + h <= r->g_y + r->g_h;
}

static void check_text(GAMEUI *u, const char *when)
{
	short i, k;

	for (i = 0; i < ntxt; i++)
	{
		if (!inside(txt[i].x, txt[i].y, txt[i].w, txt[i].h, &u->work))
		{
			fprintf(stderr, "%s: \"%s\" at %d,%d %dx%d leaves the window\n",
			        when, txt[i].s, txt[i].x, txt[i].y, txt[i].w, txt[i].h);
			fail("text outside the window", txt[i].x, txt[i].y);
		}
		for (k = 0; k < GU_NCARD; k++)
		{
			const GRECT *c = &u->card[k];

			if (c->g_w > 0 && txt[i].x >= c->g_x && txt[i].x < c->g_x + c->g_w &&
			    txt[i].y >= c->g_y && txt[i].y < c->g_y + c->g_h &&
			    !inside(txt[i].x, txt[i].y, txt[i].w, txt[i].h, c))
			{
				fprintf(stderr, "%s: \"%s\" leaves card %d\n", when, txt[i].s, k - GU_SIDES);
				fail("text outside its card", txt[i].x, txt[i].y);
			}
		}
		/* the band, info and status strings stay in their own strips */
		if (txt[i].y >= u->info.g_y && txt[i].y < u->info.g_y + u->info.g_h &&
		    !inside(txt[i].x, txt[i].y, txt[i].w, txt[i].h, &u->info))
		{
			fprintf(stderr, "%s: \"%s\" leaves the info panel\n", when, txt[i].s);
			fail("text outside the info panel", txt[i].x, txt[i].y);
		}
		if (txt[i].y >= u->stat.g_y && !inside(txt[i].x, txt[i].y, txt[i].w, txt[i].h, &u->stat))
		{
			fprintf(stderr, "%s: \"%s\" leaves the status strip\n", when, txt[i].s);
			fail("text outside the status strip", txt[i].x, txt[i].y);
		}
	}
}

#define SENT_R 0xff
#define SENT_G 0x00
#define SENT_B 0xff

static void sentinel(void)
{
	long i;

	for (i = 0; i < (long) SCR_W * SCR_H; i++)
	{
		scr[i*4+0] = 0; scr[i*4+1] = SENT_R; scr[i*4+2] = SENT_G; scr[i*4+3] = SENT_B;
	}
}

static int is_sent(short x, short y)
{
	const unsigned char *p = scr + ((long) y * SCR_W + x) * 4;

	return p[1] == SENT_R && p[2] == SENT_G && p[3] == SENT_B;
}

/* nothing outside the window; every pixel inside it painted */
static void check_pixels(GAMEUI *u, const char *when)
{
	short x, y;
	int out = 0, hole = 0;

	for (y = 0; y < SCR_H; y += 3)
		for (x = 0; x < SCR_W; x += 3)
		{
			int in = x >= u->work.g_x && x < u->work.g_x + u->work.g_w &&
			         y >= u->work.g_y && y < u->work.g_y + u->work.g_h;

			if (!in && !is_sent(x, y) && !out++)
				fprintf(stderr, "%s: pixel %d,%d outside the window was written\n", when, x, y);
			if (in && is_sent(x, y) && !hole++)
			{
				int k2;
				fprintf(stderr, "%s: pixel %d,%d inside the window left unpainted\n", when, x, y);
				for (k2 = 0; k2 < GU_NCARD; k2++)
					if (u->card[k2].g_w && x >= u->card[k2].g_x && x < u->card[k2].g_x + u->card[k2].g_w &&
					    y >= u->card[k2].g_y && y < u->card[k2].g_y + u->card[k2].g_h)
						fprintf(stderr, "  in card %d (%d,%d %dx%d) game %ld\n", k2 - GU_SIDES,
						        u->card[k2].g_x, u->card[k2].g_y, u->card[k2].g_w, u->card[k2].g_h,
						        gameui_game_at(u, (short) (k2 - GU_SIDES)));
			}
		}
	if (out)
		fail("written outside the window", out, 0);
	if (hole)
		fail("window not fully painted", hole, 0);
}

/* the card on screen is the MFDB's pixels */
static void check_card(GAMEUI *u, short k)
{
	const GRECT *r = &u->card[GU_SIDES + k];
	long g = gameui_game_at(u, k);
	const MFDB *m;
	short x, y;
	short have, lim;

	if (g < 0 || !(m = art_of(NULL, g, (short) (k < 0 ? -k : k))))
		return;
	/* a multi-disk card carries its badge in the bottom right: the
	 * cover is checked above it */
	lim = disks_of(NULL, g, &have) > 1 ? (short) (r->g_h * 2 / 3) : r->g_h;
	for (y = 0; y < lim; y += 7)
		for (x = 0; x < r->g_w; x += 7)
		{
			const unsigned char *s = (const unsigned char *) m->fd_addr + ((long) y * m->fd_w + x) * 4;
			const unsigned char *d = scr + ((long) (r->g_y + y) * SCR_W + r->g_x + x) * 4;

			if (s[1] != d[1] || s[2] != d[2] || s[3] != d[3])
			{
				fprintf(stderr, "card %d: pixel %d,%d is not the cover's\n", k, x, y);
				fail("card pixels are not the cover", x, y);
				return;
			}
		}
}

static long cost_of(GAMEUI *u, short vh, void (*fn)(GAMEUI *, short), const GRECT *r)
{
	u->clip = *r;
	blits = 0;
	txt_reset();
	fn(u, vh);
	u->clip = u->work;
	return blits + ntxt;
}

static void draw_full(GAMEUI *u, short vh)
{
	sentinel();
	txt_reset();
	blits = 0;
	gameui_draw_clip(u, vh, &u->work);
}

static void write_ppm(const char *path, short W, short H)
{
	FILE *o = fopen(path, "wb");
	long i, x;

	if (!o)
		return;
	fprintf(o, "P6\n%d %d\n255\n", W + 80, H + 80);
	for (i = 0; i < (long) (H + 80); i++)
		for (x = 0; x < W + 80; x++)
		{
			const unsigned char *p = scr + (i * SCR_W + x) * 4;
			fputc(p[1], o); fputc(p[2], o); fputc(p[3], o);
		}
	fclose(o);
}

/* ------------------------------------------------------------ gamelib -- */
static void touch(const char *dir, const char *name)
{
	char p[512];
	FILE *f;

	sprintf(p, "%s/%s", dir, name);
	f = fopen(p, "wb");
	if (f)
	{
		fputs("x", f);
		fclose(f);
	}
}

static void lib_tests(const char *scratch)
{
	char title[GL_TITLELEN], tags[GL_TITLELEN], d1[512], d2[512], d3[512];
	short ste, dn, nd;
	long n, i;

	gl_clean("Turrican_II_(1991)(Rainbow Arts)(Disk 1 of 2).st", title, (int) sizeof title,
	         tags, (int) sizeof tags, &ste, &dn, &nd);
	if (strcmp(title, "Turrican II") || dn != 1 || nd != 2 || ste)
		fail("clean: TOSEC name with disk 1 of 2", dn, nd);
	if (strcmp(tags, "(1991)(Rainbow Arts)(Disk 1 of 2)"))
		fail("clean: tags kept", 0, 0);
	gl_clean("Xenon 2 - Megablast (STe).msa", title, (int) sizeof title, tags, (int) sizeof tags,
	         &ste, &dn, &nd);
	if (strcmp(title, "Xenon 2 - Megablast") || !ste || dn != 0)
		fail("clean: (STe) and a dash in the title", ste, dn);
	gl_clean("Steel.st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (ste || strcmp(title, "Steel"))
		fail("clean: 'Steel' is not an STE game", ste, 0);
	gl_clean("Speedball_2_Disk2.ST", title, (int) sizeof title, tags, (int) sizeof tags,
	         &ste, &dn, &nd);
	if (dn != 2 || strcmp(title, "Speedball 2"))
		fail("clean: Disk2 without tags", dn, 0);
	/* "disk" inside a title is not a disk number; a TOSEC tag is */
	gl_clean("ZikDisk 3 (1991)(Overlanders).st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (dn != 0 || strcmp(title, "ZikDisk 3"))
		fail("clean: ZikDisk 3 is a title", dn, 0);
	gl_clean("Wonder Disk 2 (1990)(Wonder)(Disk 1 of 2).st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (dn != 1 || nd != 2 || strcmp(title, "Wonder Disk 2"))
		fail("clean: Wonder Disk 2, disk 1 of 2", dn, nd);
	gl_clean("Mission Disk Volume 1 (1989)(X).st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (dn != 0)
		fail("clean: Mission Disk Volume 1 is a title", dn, 0);
	gl_clean("Odd (1990)(X)(Disk 1 of y).st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (dn != 1)
		fail("clean: Disk 1 of y", dn, 0);
	gl_clean("Pandora_disk_3.st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (dn != 3 || strcmp(title, "Pandora"))
		fail("clean: bare name ending in disk_3", dn, 0);
	gl_clean("(1990)[a].st", title, (int) sizeof title, tags, (int) sizeof tags, &ste, &dn, &nd);
	if (!title[0])
		fail("clean: all tags left an empty title", 0, 0);
	gl_clean("Lethal Xcess [STE] - Disk A.st", title, (int) sizeof title, tags, (int) sizeof tags,
	         &ste, &dn, &nd);
	if (!ste || strcmp(title, "Lethal Xcess"))
		fail("clean: [STE] tag", ste, 0);

	/* a .PI1: palette 0 black, 15 white, a white left half */
	{
		unsigned char pi1[32034];
		unsigned char *rgb;
		int w, h, x;

		memset(pi1, 0, sizeof pi1);
		pi1[2 + 15 * 2] = 0x07; pi1[2 + 15 * 2 + 1] = 0x77;	/* white  */
		for (x = 0; x < 160; x += 16)			/* pixels 0..159 colour 15 */
		{
			int y;
			for (y = 0; y < 200; y++)
			{
				unsigned char *g = pi1 + 34 + y * 160 + (x >> 4) * 8;
				g[0] = g[1] = g[2] = g[3] = g[4] = g[5] = g[6] = g[7] = 0xff;
			}
		}
		/* pixel 160 colour 1 on row 0 */
		pi1[34 + 10 * 8] = 0x80;
		/* a plain ST palette: 7 is full */
		rgb = gl_decode_st(pi1, (long) sizeof pi1, 0, &w, &h);
		if (!rgb || w != 320 || h != 200)
			fail("PI1 decode", w, h);
		else
		{
			if (rgb[0] != 255 || rgb[1] != 255 || rgb[2] != 255)
				fail("PI1: ST 0x777 is not white", rgb[0], rgb[2]);
			if (rgb[(199 * 320 + 319) * 3] != 0)
				fail("PI1: colour 0 is not black", 0, 0);
		}
		gl_free_rgb(rgb);
		/* an STE palette: the fourth bit is the low one, 15 is full */
		pi1[2 + 15 * 2] = 0x0f; pi1[2 + 15 * 2 + 1] = 0xff;
		pi1[2 + 1 * 2] = 0x08;  pi1[2 + 1 * 2 + 1] = 0x00;
		rgb = gl_decode_st(pi1, (long) sizeof pi1, 0, &w, &h);
		if (!rgb)
			fail("PI1 decode (STE)", 0, 0);
		else
		{
			if (rgb[0] != 255 || rgb[2] != 255)
				fail("PI1: STE 0xFFF is not white", rgb[0], rgb[2]);
			if (rgb[160 * 3] != 17 || rgb[160 * 3 + 1] != 0)
				fail("PI1: STE 0x800 is not the lowest red", rgb[160 * 3], rgb[160 * 3 + 1]);
		}
		gl_free_rgb(rgb);
		pi1[1] = 1;					/* medium res: refused */
		if ((rgb = gl_decode_st(pi1, (long) sizeof pi1, 0, &w, &h)) != NULL)
		{
			fail("PI1: medium resolution accepted", 0, 0);
			gl_free_rgb(rgb);
		}
	}

	/* real files, when run.sh could make them (python3 + PIL) */
	{
		static const char *ext[] = { "png", "jpg" };
		int e;

		for (e = 0; e < 2; e++)
		{
			char p[512];
			int w, h, a;
			unsigned char *rgb;
			FILE *f;

			sprintf(p, "%s/t.%s", scratch, ext[e]);
			if (!(f = fopen(p, "rb")))
			{
				printf("no %s to decode: skipped\n", p);
				continue;
			}
			fclose(f);
			rgb = gl_load_rgb(p, &w, &h, &a);
			if (!rgb || w != 120 || h != 160 || a != 100)
				fail("decode a real file", w, h);
			else if (rgb[0] < 200 || rgb[1] > 60 || rgb[2] > 60)	/* red top-left */
				fail("decoded pixels", rgb[0], rgb[1]);
			gl_free_rgb(rgb);
		}
	}

	/* a card from a screen-format picture is the same as from RGB */
	{
		enum { PW = 37, PH = 23, CW = 64, CH = 40 };
		unsigned char rgb[PW * PH * 3], dev[PW * PH * 4];
		static unsigned char a[CW * CH * 4], b[CW * CH * 4];
		int i;

		for (i = 0; i < PW * PH; i++)
		{
			rgb[i * 3] = (unsigned char) i; rgb[i * 3 + 1] = (unsigned char) (i >> 3);
			rgb[i * 3 + 2] = (unsigned char) (255 - i);
			dev[i * 4] = 0; dev[i * 4 + 1] = rgb[i * 3];
			dev[i * 4 + 2] = rgb[i * 3 + 1]; dev[i * 4 + 3] = rgb[i * 3 + 2];
		}
		gl_card(a, CW, CH, 32, 0x203040L, rgb, PW, PH, 0x0067C0L, 3);
		gl_card_dev(b, CW, CH, 32, 0x203040L, dev, PW, PH, 0x0067C0L, 3);
		if (memcmp(a, b, sizeof a))
			fail("card from screen pixels differs from the RGB one", 0, 0);
		gl_card(a, CW, CH, 32, 0x203040L, rgb, PW, PH, -1L, 3);
		gl_card_dev(b, CW, CH, 32, 0x203040L, dev, PW, PH, -1L, 3);
		if (memcmp(a, b, sizeof a))
			fail("card without a ring differs", 0, 0);
	}

	/* fit */
	{
		int fw, fh;

		gl_fit_size(320, 200, 120, 300, 400, &fw, &fh);
		if (fw != 300 || fh != 225)
			fail("fit: ST screen into a portrait card", fw, fh);
		gl_fit_size(600, 900, 100, 300, 400, &fw, &fh);
		if (fh != 400 || fw != 266)
			fail("fit: tall box art", fw, fh);
	}

	/* a tree: root/A, root/B/C, root/ART */
	sprintf(d1, "%s/psg", scratch);
	mkdir(d1, 0755);
	sprintf(d2, "%s/psg/1M", scratch);
	mkdir(d2, 0755);
	sprintf(d3, "%s/psg/1M/deep", scratch);
	mkdir(d3, 0755);
	touch(d1, "Xenon 2 (1989)(Image Works).st");
	touch(d1, "Xenon 2 (1989)(Image Works).png");
	touch(d1, "Xenon 2 (1989)(Image Works).pi1");	/* PNG wins */
	touch(d2, "Turrican_II_(Disk 1 of 2).st");
	touch(d2, "Turrican_II_(Disk 2 of 2).st");
	touch(d3, "Defender.MSA");
	touch(d1, "notes.txt");
	sprintf(d3, "%s/psg/ART", scratch);
	mkdir(d3, 0755);
	touch(d3, "Turrican II.jpg");			/* by title */
	touch(d3, "Defender.png");			/* by file name */
	touch(d3, "orphan.st");				/* a game in ART is not a game */

	touch(d2, "Cannon Fodder (1994)(Virgin)(Disk 1 of 3)[cr Cynix].st");
	touch(d2, "Cannon Fodder (1994)(Virgin)(Disk 2 of 3)[cr Cynix].st");
	touch(d2, "Musicdisk 2 (1991)(Overlanders).st");
	/* versions of one title: one card, the cracked one first, bad last */
	touch(d2, "Gauntlet II (1986)(Atari Corp.).st");
	touch(d2, "Gauntlet II (1986)(Atari Corp.)[a].st");
	touch(d2, "Gauntlet II (1986)(Atari Corp.)[a2].st");
	touch(d2, "Gauntlet II (1986)(Atari Corp.)[b].st");
	touch(d2, "Gauntlet II (1986)(Atari Corp.)[cr Medway Boys].st");
	touch(d2, "Cannon Fodder (1994)(Virgin)(Disk 1 of 3)[cr Cynix][a].st");
	touch(d2, "A Day at the Races (1989)(Team Software)(Disk 1 of 2)[cr MCA][a].st");
	touch(d2, "A Day at the Races v1.2 (1989)(Team Software)(Disk 2 of 2)[cr MCA].st");
	n = gl_scan(d1, 3);
	if (n != 7)
		fail("scan: games found", n, 7);
	for (i = 0; i < n; i++)
	{
		const GL_GAME *g = gl_game(i);

		if (!strcmp(g->title, "Cannon Fodder") && (g->disks != 3 || g->have != 2))
			fail("scan: 3-disk set with 2 here", g->disks, g->have);
		if (!strcmp(g->title, "Turrican II") && (g->disks != 2 || g->have != 2))
			fail("scan: 2-disk set, both here", g->disks, g->have);
		if (!strcmp(g->title, "Musicdisk 2") && (g->disks != 1 || g->have != 1))
			fail("scan: Musicdisk 2 is one game of one disk", g->disks, g->have);
		if (!strcmp(g->title, "Gauntlet II"))
		{
			if (g->nver != 5 || !strstr(g->ver[0].tags, "[cr Medway Boys]") ||
			    !strstr(g->ver[4].tags, "[b]") || strcmp(g->ver[1].tags, "(1986)(Atari Corp.)") ||
			    !strstr(g->ver[2].tags, "[a]") || !strstr(g->ver[3].tags, "[a2]"))
				fail("versions: order", g->nver, 0);
			if (g->path != g->ver[0].path)
				fail("versions: the best plays", 0, 0);
		}
		if (!strcmp(g->title, "Cannon Fodder") && (g->nver != 2 || g->ver[1].have != 2))
			fail("versions: an [a] disk 1 counts the plain disk 2 too", g->nver, 0);
		if (!strcmp(g->title, "A Day at the Races") && (g->disks != 2 || g->have != 2))
			fail("disks: a v1.2 disk 2 still belongs to the set", g->disks, g->have);
	}
	for (i = 0; i < n; i++)
	{
		const GL_GAME *g = gl_game(i);

		if (!strcmp(g->title, "Xenon 2") && (!g->art || !strstr(g->art, ".png")))
			fail("scan: art beside the game, PNG over PI1", i, 0);
		if (!strcmp(g->title, "Turrican II") && (!g->art || !strstr(g->art, "Turrican II.jpg") || g->disks != 2))
			fail("scan: ART\\<title> and disk count", i, g->disks);
		if (!strcmp(g->title, "Defender") && (!g->art || !strstr(g->art, "Defender.png")))
			fail("scan: ART\\<name>", i, 0);
	}
	if (gl_with_art() != 3)
		fail("scan: pictures attached", gl_with_art(), 3);
	if (n == 7 && strcmp(gl_game(2)->title, "Defender"))
		fail("scan: sorted by title", 0, 0);
	if (gl_find_letter(0, 'x') != 6 || gl_find_letter(6, 'd') != 2)
		fail("find_letter wraps", gl_find_letter(0, 'x'), gl_find_letter(6, 'd'));
	{
		char ap[600];
		long gi;

		sprintf(ap, "%s/Gauntlet II (1986)(Atari Corp.)[a2].st", d2);
		gi = gl_find_path(ap);
		if (gi < 0 || !strstr(gl_game(gi)->path, "[a2]") || gl_game(gi)->cur != 3)
			fail("find_path picks that version", gi, 0);
		gl_set_version(gi, 0);
	}
	/* the index: saved, loaded back the same while nothing changes,
	 * refused once a folder changes or root/depth differ */
	{
		char idx[512];
		long n2, i2;

		sprintf(idx, "%s/psgames.idx", scratch);
		if (gl_save_index(idx, d1, 3) != 0)
			fail("index: save", 0, 0);
		n2 = gl_load_index(idx, d1, 3);
		if (n2 != n)
			fail("index: loaded back a different count", n2, n);
		for (i2 = 0; i2 < n2; i2++)
		{
			const GL_GAME *g = gl_game(i2);

			if (!g || !g->title[0] || ((!strcmp(g->title, "Xenon 2") || !strcmp(g->title, "Defender")) && !g->art))
				fail("index: a game came back without its picture", i2, 0);
		}
		if (n2 == 7 && (strcmp(gl_game(5)->title, "Turrican II") || gl_game(5)->disks != 2 ||
		                gl_game(1)->have != 2 || gl_game(1)->disks != 3 ||
		                gl_game(3)->nver != 5 || !strstr(gl_game(3)->ver[4].tags, "[b]")))
			fail("index: fields", 0, 0);
		if (gl_with_art() != 3)
			fail("index: pictures counted", gl_with_art(), 3);
		if (gl_load_index(idx, d1, 2) >= 0)
			fail("index: taken for another depth", 0, 0);
		if (gl_load_index(idx, "/elsewhere", 3) >= 0)
			fail("index: taken for another folder", 0, 0);
		/* a new picture in ART changes that folder: rescan */
		{
			char artdir[512], nm[64];
			static int k = 0;

			sprintf(artdir, "%s/psg/ART", scratch);
			sprintf(nm, "new picture %d-%d.png", (int) getpid(), k++);
			sleep(1);				/* a new mtime second */
			touch(artdir, nm);
			if (gl_load_index(idx, d1, 3) >= 0)
				fail("index: taken after ART changed", 0, 0);
		}
		if (gl_scan(d1, 3) != n)
			fail("scan after the index", 0, 0);
		/* the index in the games folder itself: creating it changes the
		 * folder's time, and it must still be taken at the next start */
		{
			char in_root[600];

			sprintf(in_root, "%s/PSGAMES.IDX", d1);
			remove(in_root);
			sleep(1);
			if (gl_save_index(in_root, d1, 3) != 0)
				fail("index: save into the games folder", 0, 0);
			if (gl_load_index(in_root, d1, 3) != n)
				fail("index: saved in the games folder, then refused as out of date", 0, 0);
			if (gl_scan(d1, 3) != n)
				fail("scan with an index in the folder", 0, 0);
		}
	}
	if (gl_scan(d1, 0) != 1)
		fail("scan: depth 0 stays in the root", gl_count(), 1);
	{
		/* the root only, but its ART folder is still read */
		char r0[512], a0[512], s0[512];
		long i0;

		sprintf(r0, "%s/psg0", scratch);
		sprintf(a0, "%s/psg0/ART", scratch);
		sprintf(s0, "%s/psg0/sub", scratch);
		mkdir(r0, 0755);
		mkdir(a0, 0755);
		mkdir(s0, 0755);
		touch(r0, "Zool (1993)(Gremlin).st");
		touch(a0, "Zool (1993)(Gremlin).png");
		touch(s0, "Other (1990)(X).st");
		if (gl_scan(r0, 0) != 1)
			fail("scan: depth 0 looked in a folder under the root", gl_count(), 1);
		for (i0 = 0; i0 < gl_count(); i0++)
			if (!gl_game(i0)->art || !strstr(gl_game(i0)->art, "ART"))
				fail("scan: depth 0 still finds the picture in ART", 0, 0);
		/* a games folder below the share: the share's ART serves it */
		{
			char g0[600], ga[600];
			long j;

			sprintf(g0, "%s/psg0/Extra", scratch);
			sprintf(ga, "%s/psg0/Extra/Games", scratch);
			mkdir(g0, 0755);
			mkdir(ga, 0755);
			touch(ga, "Turrican II (1991)(Rainbow Arts).st");
			touch(a0, "Turrican II (1991)(Rainbow Arts).png");
			if (gl_scan(ga, 0) != 1)
				fail("scan: Extra/Games", gl_count(), 1);
			for (j = 0; j < gl_count(); j++)
				if (!gl_game(j)->art || !strstr(gl_game(j)->art, "psg0/ART"))
					fail("scan: the share's ART is not read for a folder below it", 0, 0);
		}
	}
	sprintf(d3, "%s/psg/none", scratch);
	if (gl_scan(d3, 3) >= 0)
		fail("scan: a missing root is an error", 0, 0);
	gl_free();
}

int main(int argc, char **argv)
{
	GAMEUI u;
	short vh = 1, W, H, mw, mh, k;
	long full;

	if (argc < 4)
	{
		fprintf(stderr, "usage: harness <file.SKN> <out.ppm> <scratch>\n");
		return 2;
	}
	if (!apj_skin_load(vh, argv[1]))
	{
		fprintf(stderr, "could not load %s\n", argv[1]);
		return 2;
	}
	apj_init(vh);
	if (!apj_on)
		fail("theme pens not loaded", 0, 0);
	panel_rgb = apj_skin_rgb(APJ_R_PANEL);

	lib_tests(argv[3]);

	gameui_minsize(vh, &mw, &mh);
	printf("scale %d%%  minimum window %dx%d\n", apj_skin_scale(), mw, mh);
	W = (short) (SCR_W - 80);
	H = (short) (SCR_H - 80);

	memset(&u, 0, sizeof u);
	u.n = NG;
	u.sel = 0;
	u.title_of = title_of;
	u.art_of = art_of;
	u.disks_of = disks_of;
	u.heading = "Games";
	u.count = "1 / 40";
	u.title = "Turrican II";
	u.sub = "(1991)(Rainbow Arts)[cr Replicants - ST Amigos][t]";
	u.meta = "1M  .  2 disks  .  ST";
	u.status = "Left/Right browse   Return play   A-Z jump   F folder   R rescan";
	u.busy = "art 3/7";
	u.empty = "No games here";
	u.hover = W_PLAY;
	u.press = -1;

	gameui_layout(&u, vh, 40, 40, W, H);
	printf("cards each side %d, centre %dx%d, smallest %dx%d\n", u.sides,
	       u.cardw[0], u.cardh[0], u.cardw[u.sides], u.cardh[u.sides]);
	if (u.sides != GU_SIDES)
		fail("a full-screen window should show every card", u.sides, GU_SIDES);
	for (k = 0; k < GU_NCLS; k++)
		if (u.cardw[k] & 15)
			fail("card width not a multiple of 16", k, u.cardw[k]);
	for (k = 0; k < GU_NCARD; k++)
		if (u.card[k].g_w > 0 && !inside(u.card[k].g_x, u.card[k].g_y, u.card[k].g_w,
		                                  u.card[k].g_h, &u.stage))
			fail("card leaves the stage", k, 0);
	for (k = 1; k < GU_NCARD; k++)
		if (u.card[k].g_w > 0 && u.card[k - 1].g_w > 0 &&
		    u.card[k - 1].g_x + u.card[k - 1].g_w > u.card[k].g_x)
			fail("cards overlap", k, 0);
	make_art(&u);

	draw_full(&u, vh);
	full = blits + ntxt;
	printf("full redraw: %ld blits, %d strings\n", blits, ntxt);
	check_text(&u, "full");
	check_pixels(&u, "full");
	for (k = (short) -u.sides; k <= u.sides; k++)
		check_card(&u, k);
	write_ppm(argv[2], W, H);

	/* one step of the wheel: the seven cards and nothing else */
	{
		long c;

		u.sel = 1;
		blits = 0;
		txt_reset();
		for (k = (short) -u.sides; k <= u.sides; k++)
			gameui_draw_card(&u, vh, k);
		c = blits + ntxt;
		printf("one wheel step (some without pictures): %ld ops (full %ld)\n", c, full);
		if (c > full / 2)
			fail("a wheel step costs as much as a full redraw", c, full);
		check_text(&u, "step");
		for (k = (short) -u.sides; k <= u.sides; k++)
			check_card(&u, k);

		/* every game a picture, no badges: a step is exactly one blit per card */
		with_disks = 0;
		all_art = 1;
		make_art(&u);
		u.sel = 10;
		blits = 0;
		txt_reset();
		for (k = (short) -u.sides; k <= u.sides; k++)
			gameui_draw_card(&u, vh, k);
		c = blits + ntxt;
		printf("one wheel step over pictures: %ld ops\n", c);
		if (c != 2 * u.sides + 1)
			fail("a step over pictures is not one blit per card", c, 2 * u.sides + 1);
		for (k = (short) -u.sides; k <= u.sides; k++)
			check_card(&u, k);
		all_art = 0;
		with_disks = 1;
		make_art(&u);
	}

	/* the info panel and the status strip: a few ops each */
	{
		long c;

		c = cost_of(&u, vh, gameui_draw_info, &u.info);
		printf("info repaint: %ld ops\n", c);
		if (c > 16)
			fail("info repaint", c, 16);
		check_text(&u, "info");
		c = cost_of(&u, vh, gameui_draw_status, &u.stat);
		printf("status repaint: %ld ops\n", c);
		if (c > 14)
			fail("status repaint", c, 14);
	}
	/* a hover: one widget */
	{
		GRECT r;
		long c;

		gameui_widget_rect(&u, W_PLAY, &r);
		u.clip = r;
		blits = 0;
		txt_reset();
		gameui_draw_widget(&u, vh, W_PLAY);
		u.clip = u.work;
		c = blits + ntxt;
		printf("one widget repaint: %ld ops\n", c);
		if (c > 12)
			fail("one widget repaint", c, 12);
		gameui_widget_rect(&u, W_RIGHT, &r);
		u.clip = r;
		blits = 0;
		txt_reset();
		gameui_draw_widget(&u, vh, W_RIGHT);
		u.clip = u.work;
		c = blits + ntxt;
		printf("one arrow repaint: %ld ops\n", c);
		if (c > 12)
			fail("one arrow repaint", c, 12);
		{
			/* the chevron is there: ink in its box, inside the box only */
			long ink = 0;
			short x, y;
			long pr = apj_skin_rgb(APJ_R_PANEL);

			for (y = r.g_y; y < r.g_y + r.g_h; y++)
				for (x = r.g_x; x < r.g_x + r.g_w; x++)
				{
					const unsigned char *p = scr + ((long) y * SCR_W + x) * 4;
					long v = (long) p[1] << 16 | (long) p[2] << 8 | p[3];

					if (v != pr)
						ink++;
				}
			printf("chevron: %ld of %d pixels inked\n", ink, r.g_w * r.g_h);
			if (ink < (long) r.g_w * r.g_h / 8)
				fail("the chevron is not drawn", ink, 0);
		}
	}
	/* a thin WM_REDRAW strip is much cheaper than the whole */
	{
		GRECT strip;

		strip.g_x = 40; strip.g_y = (short) (40 + H / 2); strip.g_w = W; strip.g_h = 6;
		blits = 0;
		txt_reset();
		gameui_draw_clip(&u, vh, &strip);
		printf("6 px strip redraw: %ld ops (full %ld)\n", blits + ntxt, full);
		if (blits + ntxt > full * 2 / 3)
			fail("strip redraw not cheaper than a full one", blits + ntxt, full);
	}
	/* hit testing */
	{
		const GRECT *c0 = &u.card[GU_SIDES];
		GRECT p;

		if (gameui_hit(&u, (short) (c0->g_x + 3), (short) (c0->g_y + 3)) != W_CARD + GU_SIDES)
			fail("hit: centre card", 0, 0);
		c0 = &u.card[0];
		if (gameui_hit(&u, (short) (c0->g_x + 3), (short) (c0->g_y + 3)) != W_CARD)
			fail("hit: leftmost card", 0, 0);
		gameui_widget_rect(&u, W_PLAY, &p);
		if (gameui_hit(&u, (short) (p.g_x + 2), (short) (p.g_y + 2)) != W_PLAY)
			fail("hit: play", 0, 0);
		if (gameui_hit(&u, 5, 5) != -1)
			fail("hit outside the window", 0, 0);
		/* the arrows: in the stage, clear of every card, hit as arrows */
		{
			static const short ids[2] = { W_LEFT, W_RIGHT };
			int i2, k2;

			for (i2 = 0; i2 < 2; i2++)
			{
				GRECT ar;

				gameui_widget_rect(&u, ids[i2], &ar);
				if (ar.g_w <= 0)
				{
					fail("no arrow", i2, 0);
					continue;
				}
				if (!inside(ar.g_x, ar.g_y, ar.g_w, ar.g_h, &u.stage))
					fail("arrow leaves the stage", i2, 0);
				for (k2 = 0; k2 < GU_NCARD; k2++)
				{
					const GRECT *c = &u.card[k2];

					if (c->g_w > 0 && ar.g_x < c->g_x + c->g_w && c->g_x < ar.g_x + ar.g_w &&
					    ar.g_y < c->g_y + c->g_h && c->g_y < ar.g_y + ar.g_h)
						fail("arrow overlaps a card", i2, k2);
				}
				if (gameui_hit(&u, (short) (ar.g_x + ar.g_w / 2), (short) (ar.g_y + ar.g_h / 2)) != ids[i2])
					fail("arrow not hit", i2, 0);
			}
		}
	}
	/* wrap, and no wrap for a short list */
	if (gameui_game_at(&u, -3) != (u.sel + NG - 3) % NG)
		fail("wheel wraps", 0, 0);
	u.n = 3;
	u.sel = 0;
	if (gameui_game_at(&u, -1) != -1 || gameui_game_at(&u, 2) != 2 || gameui_game_at(&u, 3) != -1)
		fail("a short list does not wrap", 0, 0);
	if (gameui_slot_of(&u, 2) != 2 || gameui_slot_of(&u, 7) != -99)
		fail("slot_of", 0, 0);

	/* -------- awkward models ------------------------------------------ */
	draw_full(&u, vh);
	check_text(&u, "three games");
	check_pixels(&u, "three games");

	u.n = 1;
	draw_full(&u, vh);
	check_text(&u, "one game");
	check_pixels(&u, "one game");

	u.n = 0;
	u.title = u.sub = u.meta = u.busy = u.count = NULL;
	draw_full(&u, vh);
	check_text(&u, "empty");
	check_pixels(&u, "empty");

	u.n = NG;
	u.sel = 38;
	u.heading = "Games on Z:\\a folder with a name longer than any band could ever hold";
	u.count = "99999 / 99999";
	u.title = NAMES[38];
	u.sub = "(1991)(A Publisher With A Very Long Name)(Disk 1 of 9)[cr Replicants - ST Amigos][t +2 Elite][a][!]";
	u.meta = "a\\deep\\folder\\tree\\that\\goes\\on\\and\\on\\and\\on  .  9 disks  .  STE";
	u.status = "Could not start Z:\\STBOX\\STBOX.PRG: the file was not found, and this message goes on for a long time";
	u.busy = "art 9999/9999 and then some";
	draw_full(&u, vh);
	check_text(&u, "widest");
	check_pixels(&u, "widest");

	/* short and wide, tall and narrow, the minimum, far below it */
	{
		static const short sz[][2] = { { 1840, 420 }, { 420, 1000 }, { 0, 0 }, { -1, -1 } };
		int i;

		for (i = 0; i < 4; i++)
		{
			short w = sz[i][0], h = sz[i][1];
			char when[48];

			if (w == 0) { w = mw; h = mh; }
			if (w < 0)  { w = (short) (mw / 2); h = (short) (mh / 2); }
			gameui_layout(&u, vh, 40, 40, w, h);
			make_art(&u);
			draw_full(&u, vh);
			sprintf(when, "%dx%d", w, h);
			check_text(&u, when);
			check_pixels(&u, when);
			for (k = (short) -u.sides; k <= u.sides; k++)
				check_card(&u, k);
			printf("%s: %d each side, centre %dx%d\n", when, u.sides, u.cardw[0], u.cardh[0]);
			if (i == 2 && u.cardw[0] <= 0)
				fail("no cards at the minimum size", w, h);
		}
	}

	free_art();
	apj_skin_free();
	printf(fails ? "%d CHECK(S) FAILED\n" : "all checks passed\n", fails);
	return fails ? 1 : 0;
}
