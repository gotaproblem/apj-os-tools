/*
 * gamelib.h - PSGAMES's library: the game list, the art that goes with
 * each game, and the cover pictures the wheel blits.
 *
 * No GEM in here. It builds on a Linux host (tests/psgames) against the
 * C library alone, so the scan, the title cleaning, the art lookup and
 * the picture scaling are all tested without an Atari.
 *
 *   gl_scan(root, depth)   walk a folder tree for .ST / .MSA images and
 *                          the art beside them (or in <root>\ART\)
 *   gl_game(i)             one entry, sorted by title
 *   gl_art_path(i)         the picture for a game, "" if it has none
 *   gl_load_rgb()          PNG, JPEG (stb_image), DEGAS .PI1, NEOchrome
 *   gl_fit()               a picture -> a card in screen format, ready
 *                          for one vro_cpyfm
 */

#ifndef GAMELIB_H
#define GAMELIB_H

#define GL_PATHLEN	320
#define GL_TITLELEN	96

/*
 * One version of a title. TOSEC keeps every dump it knows of a disk:
 * "Game (1990)(X).st", "...[a].st", "...[a2].st" (alternate dumps),
 * "...[cr Y].st" (cracked by Y), "...[t].st" (trainer), "...[m Z]"
 * (modified), "...[b]" (bad dump). They are one game, so they are one
 * card on the wheel; the versions are listed under it, best first.
 */
typedef struct
{
	char  *path;
	char  *tags;
	short  ste, disks, have;
} GL_VER;

typedef struct
{
	char  *path;		/* the image, full path                       */
	char  *title;		/* "Turrican II"                               */
	char  *tags;		/* "(1991)(Rainbow Arts)[cr Replicants]", or "" */
	char  *dir;		/* the folder it was found in, relative to root */
	char  *art;		/* the picture's full path, or NULL            */
	short  ste;		/* 1 = the name says STE                       */
	short  disks;		/* disks in the set: "of N", or more if more found */
	short  have;		/* disks of the set actually in the folder     */
	/* path, tags, ste, disks and have above are those of ver[cur] */
	GL_VER *ver;		/* every version of this title, best first     */
	short  nver;
	short  cur;		/* the one that plays                          */
} GL_GAME;

/* make version v of game i the one that plays (and the one shown) */
void  gl_set_version(long i, short v);

/* scan: 0..n games found, <0 = the root could not be opened */
long  gl_scan(const char *root, int maxdepth);
void  gl_free(void);
long  gl_count(void);
const GL_GAME *gl_game(long i);
long  gl_with_art(void);			/* how many have a picture      */

/* first game after 'from' (wrapping) whose title starts with c, or -1 */
long  gl_find_letter(long from, char c);
/* the game with this image path (case-insensitive), or -1; that
 * version becomes the game's current one */
long  gl_find_path(const char *path);

/*
 * Title cleaning, exposed for the harness. "Turrican_II_(1991)(Rainbow
 * Arts)(Disk 1 of 2).st" -> title "Turrican II", tags "(1991)(Rainbow
 * Arts)", diskno 1, ndisks 2. diskno is 0 when the name has no disk
 * number (a single-disk game).
 */
void  gl_clean(const char *fname, char *title, int tn, char *tags, int ln,
               short *ste, short *diskno, short *ndisks);

/*
 * Pictures. gl_load_rgb() returns 8-bit RGB (3 bytes a pixel, rows
 * packed) from malloc(), or NULL. *aspect is the height a pixel should
 * be drawn at, in percent: 100 for PNG/JPEG, 120 for an ST low-res
 * screen (320x200 shown on a 4:3 monitor).
 */
unsigned char *gl_load_rgb(const char *path, int *w, int *h, int *aspect);
void  gl_free_rgb(unsigned char *p);

/* the allocator pictures use (TT-RAM first on the Atari); a picture
 * from gl_load_rgb / gl_decode_st goes back with gl_free_rgb, a buffer
 * from gl_malloc with gl_mfree */
#include <stddef.h>
void *gl_malloc(size_t n);
void  gl_mfree(void *p);
void *gl_realloc(void *p, size_t n);

/* decode an in-memory DEGAS .PI1 / NEOchrome .NEO (exposed for tests) */
unsigned char *gl_decode_st(const unsigned char *buf, long n, int neo, int *w, int *h);

/*
 * Area-average scale of src (sw x sh, RGB) into dst (dw x dh, RGB). Used
 * once from the big picture to the centre card and then from that to
 * the smaller ones, so the expensive pass over a 1000-line JPEG happens
 * once per game.
 */
void  gl_scale(const unsigned char *src, int sw, int sh,
               unsigned char *dst, int dw, int dh);

/*
 * The fitted size of a sw x sh picture (pixel aspect 'aspect' percent)
 * inside a box of bw x bh, keeping its shape.
 */
void  gl_fit_size(int sw, int sh, int aspect, int bw, int bh, int *fw, int *fh);

/*
 * Compose a card in SCREEN format (planes 16 or 32, big-endian, the way
 * the VDI wants an MFDB in device format) of cw x ch pixels, cw a
 * multiple of 16:
 *   - the whole card in 'card' (0x00RRGGBB),
 *   - an rgb picture of pw x ph centred on it (pw <= cw - 2*inset ...),
 *   - when 'ring' >= 0, a frame 'ringw' pixels wide in that colour round
 *     the edge (the selected card's accent).
 * dst must hold cw * ch * planes / 8 bytes.
 */
void  gl_card(void *dst, int cw, int ch, int planes, long card,
              const unsigned char *rgb, int pw, int ph,
              long ring, int ringw);

/*
 * The same card, from a picture that is already in screen format (pw x ph
 * pixels, rows packed) - what the PSIMG NatFeat hands back after the Pi
 * has decoded and scaled it. The 68k only copies rows.
 */
void  gl_card_dev(void *dst, int cw, int ch, int planes, long card,
                  const void *pic, int pw, int ph, long ring, int ringw);

/*
 * The scan, kept on disk. gl_save_index() writes what the last scan found
 * and every folder it opened with that folder's time; gl_load_index()
 * brings it back for the same root and depth if no folder has changed
 * since (a stat per folder), else returns -1 - scan then, and save again.
 */
int   gl_save_index(const char *file, const char *root, int depth);
long  gl_load_index(const char *file, const char *root, int depth);

#endif /* GAMELIB_H */
