/*
 * gameui.h - PSGAMES's window, drawn out of an APJSKIN sheet.
 *
 *   +--------------------------------------------------------------+
 *   | Games   12 / 340                            [open] [rescan]  |  band
 *   |                                                              |
 *   |          ___      _____     _______     _____      ___       |
 *   |   __    |   |    |     |   |       |   |     |    |   |   __ |  the wheel:
 *   |  |  |   |   |    |     |   | sel.  |   |     |    |   |  |  ||  covers on an
 *   |  |__|   |___|    |_____|   |       |   |_____|    |___|  |__||  arc, the
 *   |                             |_______|                        |  selected one
 *   |                                                              |  big, centred
 *   |                        Turrican II                           |  info
 *   |              (1991)(Rainbow Arts)[cr Replicants]             |
 *   |                  1M \ 2 disks \ ST                           |
 *   |                          [ Play ]                            |
 *   | <- -> browse   Return play   A-Z jump            art 3/7...  |  status
 *   +--------------------------------------------------------------+
 *
 * Every card is ONE blit: the app keeps, per game, the cover already
 * composed onto its card in screen format at each of the four card
 * sizes (gamelib.c gl_card) - the centre size carries the accent frame
 * baked in. A step of the wheel is therefore seven blits and no erase,
 * and nothing flickers. A game with no picture gets a card drawn from
 * the sheet with its title on it.
 *
 * No GEM in here beyond the VDI: this builds on a Linux host against
 * tests/stubvdi.h (tests/psgames).
 */

#ifndef GAMEUI_H
#define GAMEUI_H

#include <gem.h>
#include "../apjgui/apjskin.h"

#define GU_SIDES	3			/* cards each side, at most  */
#define GU_NCARD	(2 * GU_SIDES + 1)
#define GU_NCLS		(GU_SIDES + 1)		/* card sizes: 0 = centre    */

/* widget ids - also the indices apj_lay_hit() gives back */
enum
{
	W_FOLDER, W_RESCAN, W_PLAY,
	W_LEFT, W_RIGHT,			/* the arrows either side of the wheel */
	W_CARD,					/* W_CARD + k + GU_SIDES     */
	W_N = W_CARD + GU_NCARD
};

#define GAMEUI_MAXLAY	(W_N + 2)

typedef struct
{
	long   n;			/* games                                 */
	long   sel;			/* the centre one                        */

	const char *(*title_of)(void *ctx, long i);
	/* the cover for game i at card size cls (0 = centre): an MFDB in
	 * screen format exactly gameui's cardw[cls] x cardh[cls], or NULL
	 * while there is none (not loaded yet, or no picture at all) */
	const MFDB *(*art_of)(void *ctx, long i, short cls);
	/* disks in game i's set (and in *have, how many are here); a card
	 * of a set of more than one carries a "3 disks" badge. NULL = none */
	short (*disks_of)(void *ctx, long i, short *have);
	void  *ctx;

	/* strings the app formats and compares before repainting */
	const char *heading;		/* "Games"                               */
	const char *count;		/* badge: "12 / 340"                     */
	const char *title;		/* the selected game                     */
	const char *sub;		/* its tags                              */
	const char *meta;		/* folder, disks, machine                */
	const char *status;		/* key help, or what just happened      */
	const char *busy;		/* badge: "art 3/7", or ""               */
	const char *empty;		/* what the stage says with no games     */

	short  hover;			/* widget under the pointer, or -1       */
	short  press;			/* widget held down, or -1               */

	/* filled in by gameui_layout() */
	GRECT  work;
	GRECT  clip;			/* what the current redraw may touch     */
	APJ_LAY lay[GAMEUI_MAXLAY];
	short  nlay;
	short  sides;			/* cards each side that fit (0..3)       */
	short  cardw[GU_NCLS];		/* card size per class; w % 16 == 0      */
	short  cardh[GU_NCLS];
	GRECT  card[GU_NCARD];		/* where card k goes: [k + GU_SIDES]     */
	GRECT  band, stage, info, stat;
} GAMEUI;

void  gameui_layout(GAMEUI *u, short vh, short wx, short wy, short ww, short wh);

/* everything that meets clip - what WM_REDRAW wants */
void  gameui_draw_clip(GAMEUI *u, short vh, const GRECT *clip);
/* the parts, for a repaint of only what changed; each draws what meets
 * u->clip */
void  gameui_draw_band  (GAMEUI *u, short vh);
void  gameui_draw_card  (GAMEUI *u, short vh, short k);	/* k = -3..3 */
void  gameui_draw_info  (GAMEUI *u, short vh);
void  gameui_draw_status(GAMEUI *u, short vh);
void  gameui_draw_widget(GAMEUI *u, short vh, short id);	/* a tile, Play */

/* the game card k shows (-1 = an empty slot) */
long  gameui_game_at(const GAMEUI *u, short k);
/* the card slot showing game i, or -99 */
short gameui_slot_of(const GAMEUI *u, long i);

short gameui_hit(GAMEUI *u, short mx, short my);
void  gameui_widget_rect(GAMEUI *u, short id, GRECT *r);

/* the accent frame the centre card carries, device pixels: the app
 * bakes it into its centre-size covers (gl_card's ring) */
short gameui_ringw(void);

/* smallest window the layout works in, device pixels */
void  gameui_minsize(short vh, short *w, short *h);

#endif /* GAMEUI_H */
