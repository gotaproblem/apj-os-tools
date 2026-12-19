/*
 * gamelib.c - see gamelib.h.
 *
 * The scan runs once, when PSGAMES starts or the user asks for it: one
 * walk of the folder tree, collecting the disk images and every picture
 * on the way, so finding a game's art later is a bsearch and never
 * another trip to the (host) file system.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>

#include "gamelib.h"

#ifdef __MINT__
#include <mint/osbind.h>
#endif

/*
 * Pictures go in TT-RAM. A 1000-line JPEG decodes to 4 MB and the scaling
 * passes want as much again, which is more than mintlib's heap should be
 * asked to take out of ST-RAM; Mxalloc(n, 3) prefers TT-RAM and falls
 * back to ST-RAM. Every block remembers its size, which is all realloc
 * (stb's zlib output buffer grows) needs.
 */
#define GL_HDR	16		/* size word, and keeps 16-byte alignment */

void *gl_malloc(size_t n)
{
	char *p;

	if (n == 0)
		n = 1;
#ifdef __MINT__
	p = (char *) Mxalloc((long) n + GL_HDR, 3);
	if ((long) p == -32L || p == NULL)	/* EINVFN: an old TOS */
		p = (char *) Malloc((long) n + GL_HDR);
	if ((long) p <= 0L)
		return NULL;
#else
	p = (char *) malloc(n + GL_HDR);
	if (!p)
		return NULL;
#endif
	*(size_t *) p = n;
	return p + GL_HDR;
}

void gl_mfree(void *q)
{
	char *p;

	if (!q)
		return;
	p = (char *) q - GL_HDR;
#ifdef __MINT__
	Mfree(p);
#else
	free(p);
#endif
}

void *gl_realloc(void *q, size_t n)
{
	void *r;
	size_t old;

	if (!q)
		return gl_malloc(n);
	old = *(size_t *) ((char *) q - GL_HDR);
	if (n <= old)
		return q;
	r = gl_malloc(n);
	if (!r)
		return NULL;
	memcpy(r, q, old);
	gl_mfree(q);
	return r;
}

#define STBI_MALLOC(sz)		gl_malloc(sz)
#define STBI_REALLOC(p, sz)	gl_realloc(p, sz)
#define STBI_FREE(p)		gl_mfree(p)

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#include "stb_image.h"

/* the Atari wants backslashes; the host harness walks a real tree */
#ifdef __MINT__
#define SEP	'\\'
#else
#define SEP	'/'
#endif

#define MAXIMG_EDGE	4096	/* bigger than this is not box art   */

/* ------------------------------------------------------------- state --- */
static GL_GAME *games = NULL;
static long ngames = 0, capgames = 0;

typedef struct
{
	char *key;		/* lower case; "dir/base", or "@base" for ART\ */
	char *path;
	short rank;		/* png < jpg < jpeg < pi1 < neo: lower wins     */
} ARTENT;

static ARTENT *arts = NULL;
static long narts = 0, caparts = 0;
static long nwith = 0;

/*
 * Every folder the scan opened, with its modification time. A folder's
 * time changes when anything in it is added, removed or renamed - a new
 * game, a new picture in ART, a new subfolder - so if every one of them
 * still has the time it had, the list is still right and the index on
 * disk can stand in for a scan. Checking costs one stat per folder, not
 * one per file.
 */
typedef struct
{
	char *path;
	long  mtime;
} DIRENT_T;

static char *dupstr(const char *s);
static DIRENT_T *dirs = NULL;
static long ndirs = 0, capdirs = 0;

static void dir_add(const char *path, long mtime)
{
	if (ndirs >= capdirs)
	{
		long nc = capdirs ? capdirs * 2 : 32;
		DIRENT_T *n = (DIRENT_T *) realloc(dirs, (size_t) nc * sizeof(DIRENT_T));

		if (!n)
			return;
		dirs = n;
		capdirs = nc;
	}
	dirs[ndirs].path = dupstr(path);
	if (!dirs[ndirs].path)
		return;
	dirs[ndirs].mtime = mtime;
	ndirs++;
}

/* ------------------------------------------------------------ helpers -- */
static char *dupstr(const char *s)
{
	size_t n = strlen(s) + 1;
	char *p = (char *) malloc(n);

	if (p)
		memcpy(p, s, n);
	return p;
}

static void lower(char *s)
{
	for (; *s; s++)
		*s = (char) tolower((unsigned char) *s);
}

static const char *ext_of(const char *name)
{
	const char *d = strrchr(name, '.');

	return d ? d + 1 : "";
}

static int ieq(const char *a, const char *b)
{
	while (*a && *b)
	{
		if (tolower((unsigned char) *a) != tolower((unsigned char) *b))
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

static int is_disk(const char *name)
{
	const char *e = ext_of(name);

	return ieq(e, "st") || ieq(e, "msa");
}

/* 0.. = an art file and its rank, -1 = not a picture */
static int art_rank(const char *name)
{
	static const char *ext[] = { "png", "jpg", "jpeg", "pi1", "neo" };
	const char *e = ext_of(name);
	int i;

	for (i = 0; i < 5; i++)
		if (ieq(e, ext[i]))
			return i;
	return -1;
}

static void art_add(const char *key, const char *path, int rank)
{
	long i;

	for (i = 0; i < narts; i++)		/* PNG over JPEG over .PI1 ... */
		if (!strcmp(arts[i].key, key))
		{
			if (rank < arts[i].rank)
			{
				char *p = dupstr(path);

				if (p)
				{
					free(arts[i].path);
					arts[i].path = p;
					arts[i].rank = (short) rank;
				}
			}
			return;
		}
	if (narts >= caparts)
	{
		long nc = caparts ? caparts * 2 : 256;
		ARTENT *n = (ARTENT *) realloc(arts, (size_t) nc * sizeof(ARTENT));

		if (!n)
			return;
		arts = n;
		caparts = nc;
	}
	arts[narts].key = dupstr(key);
	arts[narts].path = dupstr(path);
	arts[narts].rank = (short) rank;
	if (!arts[narts].key || !arts[narts].path)
	{
		free(arts[narts].key);
		free(arts[narts].path);
		return;
	}
	narts++;
}

static int art_cmp(const void *a, const void *b)
{
	return strcmp(((const ARTENT *) a)->key, ((const ARTENT *) b)->key);
}

static const char *art_find(const char *key)
{
	ARTENT k, *r;

	if (!narts)
		return NULL;
	k.key = (char *) key;
	r = (ARTENT *) bsearch(&k, arts, (size_t) narts, sizeof(ARTENT), art_cmp);
	return r ? r->path : NULL;
}

/* ------------------------------------------------------------ titles --- */
/*
 * The disk number in a name. A TOSEC name (it has tags) says it in a tag
 * of its own - "(Disk 2 of 3)", "(Disk 2)", "(Disk 1 of y)" - and only
 * there: "Musicdisk 3", "ZikDisk 2", "Wonder Disk 2", "Mission Disk
 * Volume 1" are titles, not disk numbers. A bare name ("Speedball_2_Disk2")
 * may end in one. *no = 0 when there is none; *of = 1 when unknown.
 * *at / *len give the part of s that says it, for the set key.
 */
static int is_disk_word(const char *p)
{
	return tolower((unsigned char) p[0]) == 'd' && tolower((unsigned char) p[1]) == 'i' &&
	       tolower((unsigned char) p[2]) == 's' && tolower((unsigned char) p[3]) == 'k';
}

static void disk_at(const char *s, short *no, short *of, int *at, int *len)
{
	const char *p, *q;

	*no = 0;
	*of = 1;
	*at = *len = 0;
	if (strchr(s, '('))
	{
		for (p = strchr(s, '('); p; p = strchr(p + 1, '('))
		{
			if (!is_disk_word(p + 1))
				continue;
			q = p + 5;
			while (*q == ' ')
				q++;
			if (!isdigit((unsigned char) *q))
				continue;
			*no = (short) atoi(q);
			while (isdigit((unsigned char) *q))
				q++;
			while (*q == ' ')
				q++;
			if (tolower((unsigned char) q[0]) == 'o' && tolower((unsigned char) q[1]) == 'f')
			{
				q += 2;
				while (*q == ' ')
					q++;
				if (isdigit((unsigned char) *q))
					*of = (short) atoi(q);
			}
			q = strchr(q, ')');
			*at = (int) (p - s);
			*len = q ? (int) (q - p + 1) : (int) strlen(p);
			if (*of < *no)
				*of = *no;
			return;
		}
		return;
	}
	/* a bare name: "... Disk 2", "..._Disk2", "...-disk_2" at its very end */
	for (p = s; *p; p++)
	{
		if (!is_disk_word(p) || (p > s && !strchr(" _-", p[-1])))
			continue;
		q = p + 4;
		while (*q == ' ' || *q == '_' || *q == '-')
			q++;
		if (!isdigit((unsigned char) *q))
			continue;
		*no = (short) atoi(q);
		while (isdigit((unsigned char) *q))
			q++;
		if (*q)
		{
			*no = 0;
			continue;			/* not the end: part of a title */
		}
		while (p > s && strchr(" _-", p[-1]))
			p--;
		*at = (int) (p - s);
		*len = (int) strlen(p);
		return;
	}
}

static void disk_no(const char *s, short *no, short *of)
{
	int at, len;

	disk_at(s, no, of, &at, &len);
}

/*
 * The set a disk belongs to: its folder and its name with the disk number
 * taken out, lower case. Disk 1, 2 and 3 of one game share it; so does
 * the game's single disk with nothing else.
 */
static void set_key(const char *path, char *out, int n)
{
	char tmp[GL_PATHLEN];
	const char *dot = strrchr(path, '.');
	const char *nm = strrchr(path, SEP);
	short no, of;
	int at, len, l;

	nm = nm ? nm + 1 : path;
	l = (int) (dot && dot > nm ? dot - path : (long) strlen(path));
	if (l >= (int) sizeof(tmp))
		l = (int) sizeof(tmp) - 1;
	memcpy(tmp, path, (size_t) l);
	tmp[l] = '\0';
	disk_at(tmp + (nm - path), &no, &of, &at, &len);
	if (len)
		memmove(tmp + (nm - path) + at, tmp + (nm - path) + at + len,
		        strlen(tmp + (nm - path) + at + len) + 1);
	strncpy(out, tmp, (size_t) n - 1);
	out[n - 1] = '\0';
	lower(out);
}

/* "STE" as a word of its own: "(STe)", "[STE]", "_STE_", " STE." */
static short says_ste(const char *s)
{
	const char *p = s;

	for (; *p; p++)
	{
		if (p == s)
			continue;
		if (tolower((unsigned char) p[0]) != 's' || tolower((unsigned char) p[1]) != 't' ||
		    tolower((unsigned char) p[2]) != 'e')
			continue;
		if (!strchr("([ _-", p[-1]))
			continue;
		if (p[3] && !strchr(")] _-.", p[3]))
			continue;
		return 1;
	}
	return 0;
}

void gl_clean(const char *fname, char *title, int tn, char *tags, int ln,
              short *ste, short *diskno, short *ndisks)
{
	char base[GL_PATHLEN];
	const char *dot;
	char *cut, *t;
	size_t n;
	short of;

	dot = strrchr(fname, '.');
	n = dot ? (size_t) (dot - fname) : strlen(fname);
	if (n >= sizeof(base))
		n = sizeof(base) - 1;
	memcpy(base, fname, n);
	base[n] = '\0';

	disk_no(base, diskno, &of);
	*ndisks = of;
	*ste = says_ste(base);

	/* TOSEC and friends: the title is everything before the first tag */
	cut = base + strcspn(base, "([");
	tags[0] = '\0';
	if (*cut)
	{
		strncpy(tags, cut, (size_t) ln - 1);
		tags[ln - 1] = '\0';
		*cut = '\0';
	}

	for (t = base; *t; t++)
		if (*t == '_')
			*t = ' ';

	/* " - Disk 1", " Disk1" left in a bare name's title */
	if (*diskno && !strchr(fname, '('))
	{
		char *d = base;

		for (; *d; d++)
			if (tolower((unsigned char) d[0]) == 'd' && tolower((unsigned char) d[1]) == 'i' &&
			    tolower((unsigned char) d[2]) == 's' && tolower((unsigned char) d[3]) == 'k' &&
			    (d == base || d[-1] == ' ' || d[-1] == '-'))
			{
				*d = '\0';
				break;
			}
	}

	/* trim spaces and a trailing " -" */
	t = base + strlen(base);
	while (t > base && (t[-1] == ' ' || t[-1] == '-'))
		*--t = '\0';
	t = base;
	while (*t == ' ')
		t++;
	if (!*t)			/* all tags, no title: show the name */
	{
		strncpy(title, fname, (size_t) tn - 1);
		title[tn - 1] = '\0';
		return;
	}
	strncpy(title, t, (size_t) tn - 1);
	title[tn - 1] = '\0';
}

/* -------------------------------------------------------------- scan ---- */
/*
 * Counting a game's disks. Disk 2 of a set is often a different dump from
 * disk 1 - "(Disk 1 of 2)[cr MCA][a]" with "(Disk 2 of 2)[cr MCA]", or a
 * "v1.2" on one disk only - so disks are matched loosely: folder and name
 * without its disk number, [...] tags or version number. Every disk 2+
 * seen is kept as (loose key, disk number); a game has its own disk 1
 * plus each DIFFERENT number found under its key.
 */
typedef struct
{
	char *key;
	short dn;
} EXTRA;

static EXTRA *extras = NULL;
static long nextra = 0, capextra = 0;

static void loose_key(const char *path, char *out, int n)
{
	char tmp[GL_PATHLEN], *o = out;
	const char *p;
	int depth = 0;

	set_key(path, tmp, (int) sizeof(tmp));		/* no extension, no disk no. */
	for (p = tmp; *p && o < out + n - 1; p++)
	{
		if (*p == '[')
		{
			depth++;
			continue;
		}
		if (*p == ']' && depth)
		{
			depth--;
			continue;
		}
		if (depth)
			continue;
		/* " v1.2" / " v2" (a version) */
		if (*p == ' ' && p[1] == 'v' && isdigit((unsigned char) p[2]))
		{
			p += 2;
			while (isdigit((unsigned char) p[1]) || (p[1] == '.' && isdigit((unsigned char) p[2])))
				p++;
			continue;
		}
		*o++ = *p;
	}
	*o = '\0';
}

static void extra_add(const char *full, short dn)
{
	char key[GL_PATHLEN];

	if (nextra >= capextra)
	{
		long nc = capextra ? capextra * 2 : 256;
		EXTRA *n = (EXTRA *) realloc(extras, (size_t) nc * sizeof(EXTRA));

		if (!n)
			return;
		extras = n;
		capextra = nc;
	}
	loose_key(full, key, (int) sizeof(key));
	if ((extras[nextra].key = dupstr(key)) != NULL)
	{
		extras[nextra].dn = dn;
		nextra++;
	}
}

static int extra_cmp(const void *a, const void *b)
{
	const EXTRA *x = (const EXTRA *) a, *y = (const EXTRA *) b;
	int c = strcmp(x->key, y->key);

	return c ? c : x->dn - y->dn;
}

/* disks on hand for the set the game at path is disk 1 of */
static short disks_here(const char *path)
{
	char key[GL_PATHLEN];
	long lo = 0, hi = nextra, i;
	short have = 1, last = 1;

	if (!nextra)
		return 1;
	loose_key(path, key, (int) sizeof(key));
	while (lo < hi)				/* first entry >= key */
	{
		long mid = (lo + hi) / 2;

		if (strcmp(extras[mid].key, key) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	for (i = lo; i < nextra && !strcmp(extras[i].key, key); i++)
		if (extras[i].dn != last)
		{
			last = extras[i].dn;
			have++;
		}
	return have;
}

static void free_extra(void)
{
	long i;

	for (i = 0; i < nextra; i++)
		free(extras[i].key);
	free(extras);
	extras = NULL;
	nextra = capextra = 0;
}

static int add_game(const char *full, const char *rel, const char *name)
{
	char title[GL_TITLELEN], tags[GL_TITLELEN];
	short ste, dn, nd;
	GL_GAME *g;

	gl_clean(name, title, (int) sizeof(title), tags, (int) sizeof(tags), &ste, &dn, &nd);
	if (dn >= 2)			/* the wheel shows disk 1 of a set */
	{
		extra_add(full, dn);	/* ... and counts the rest */
		return 0;
	}
	if (ngames >= capgames)
	{
		long nc = capgames ? capgames * 2 : 128;
		GL_GAME *n = (GL_GAME *) realloc(games, (size_t) nc * sizeof(GL_GAME));

		if (!n)
			return -1;
		games = n;
		capgames = nc;
	}
	g = &games[ngames];
	memset(g, 0, sizeof(*g));
	g->path = dupstr(full);
	g->title = dupstr(title);
	g->tags = dupstr(tags);
	g->dir = dupstr(rel);
	g->ste = ste;
	g->disks = nd;
	g->have = 1;
	if (!g->path || !g->title || !g->tags || !g->dir)
	{
		free(g->path);
		free(g->title);
		free(g->tags);
		free(g->dir);
		return -1;
	}
	ngames++;
	return 0;
}

static void walk(const char *dir, const char *rel, int depth, int in_art)
{
	DIR *d;
	struct dirent *e;
	char full[GL_PATHLEN], key[GL_PATHLEN], sub[GL_PATHLEN];
	struct stat ds;

	/* "Z:" names the current folder of Z:, "Z:\" its root */
	if (dir[0] && dir[1] == ':' && !dir[2])
		sprintf(full, "%s%c", dir, SEP);
	else
		strcpy(full, dir);
	d = opendir(full);
	if (!d)
		return;
	if (stat(full, &ds) == 0)
		dir_add(full, (long) ds.st_mtime);
	while ((e = readdir(d)) != NULL)
	{
		const char *nm = e->d_name;
		struct stat st;
		int r;

		if (nm[0] == '.')
			continue;
		if (strlen(dir) + strlen(nm) + 2 >= sizeof(full))
			continue;
		snprintf(full, sizeof(full), "%s%c%s", dir, SEP, nm);
		if (stat(full, &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
		{
			/* below the depth only an ART folder is opened: its
			 * pictures, never games in it or folders under it */
			if ((depth > 0 || (!in_art && ieq(nm, "art"))) &&
			    strlen(rel) + strlen(nm) + 2 < sizeof(sub))
			{
				if (rel[0])
					snprintf(sub, sizeof(sub), "%s%c%s", rel, SEP, nm);
				else
					strcpy(sub, nm);
				walk(full, sub, depth > 0 ? depth - 1 : 0, in_art || ieq(nm, "art"));
			}
			continue;
		}
		if (is_disk(nm) && !in_art)
		{
			if (add_game(full, rel, nm) < 0)
				break;
			continue;
		}
		r = art_rank(nm);
		if (r >= 0)
		{
			const char *dot = strrchr(nm, '.');
			size_t bl = (size_t) (dot - nm);

			/* beside the games: "dir/base"; in an ART folder: "@base" */
			if (in_art)
			{
				if (bl + 2 >= sizeof(key))
					continue;
				key[0] = '@';
				memcpy(key + 1, nm, bl);
				key[bl + 1] = '\0';
			}
			else
			{
				if (strlen(dir) + bl + 2 >= sizeof(key))
					continue;
				sprintf(key, "%s%c", dir, SEP);
				strncat(key, nm, bl);
			}
			lower(key);
			art_add(key, full, r);
		}
	}
	closedir(d);
}

static int game_cmp(const void *a, const void *b)
{
	const GL_GAME *x = (const GL_GAME *) a, *y = (const GL_GAME *) b;
	const char *p = x->title, *q = y->title;
	int c;

	for (; *p && *q; p++, q++)
	{
		c = tolower((unsigned char) *p) - tolower((unsigned char) *q);
		if (c)
			return c;
	}
	c = (unsigned char) *p - (unsigned char) *q;
	if (c)
		return c;
	return strcmp(x->tags, y->tags);
}

/* the picture for one game: beside it, then ART\<name>, then ART\<title> */
static void attach_art(GL_GAME *g)
{
	char key[GL_PATHLEN];
	const char *nm = strrchr(g->path, SEP);
	const char *dot;
	const char *p;
	size_t dl;

	nm = nm ? nm + 1 : g->path;
	dot = strrchr(nm, '.');
	dl = (size_t) (dot ? dot - g->path : (long) strlen(g->path));
	if (dl < sizeof(key))
	{
		memcpy(key, g->path, dl);
		key[dl] = '\0';
		lower(key);
		if ((p = art_find(key)) != NULL)
		{
			g->art = dupstr(p);
			return;
		}
	}
	dl = (size_t) (dot ? dot - nm : (long) strlen(nm));
	if (dl + 2 < sizeof(key))
	{
		key[0] = '@';
		memcpy(key + 1, nm, dl);
		key[dl + 1] = '\0';
		lower(key);
		if ((p = art_find(key)) != NULL)
		{
			g->art = dupstr(p);
			return;
		}
	}
	if (strlen(g->title) + 2 < sizeof(key))
	{
		key[0] = '@';
		memcpy(key + 1, g->title, strlen(g->title) + 1);
		lower(key);
		if ((p = art_find(key)) != NULL)
			g->art = dupstr(p);
	}
}

/* ------------------------------------------------------------ versions --- */
/*
 * Which of a title's dumps to play first. A verified dump [!] first; then
 * a cracked one (an uncracked image of a protected disk mostly does not
 * run - the protection was on the real disk, not in the .st); then a
 * clean dump; trainers [t], alternates [a] [a2] ..., modified [m] after
 * those, a bad dump [b] last; a set with disks missing behind a whole
 * one. Lower is better.
 */
static long ver_score(const GL_GAME *g)
{
	const char *t = g->tags;
	long sc = 0;
	const char *p;

	if (strstr(t, "[!]"))
		sc -= 100;
	if (strstr(t, "[cr"))
		sc -= 10;
	if (strstr(t, "[t"))
		sc += 5;
	for (p = t; (p = strstr(p, "[a")) != NULL; p++)
		if (p[2] == ']' || isdigit((unsigned char) p[2]))
			sc += 20 + (isdigit((unsigned char) p[2]) ? atoi(p + 2) : 1);
	if (strstr(t, "[m"))
		sc += 50;
	if (strstr(t, "[b"))
		sc += 1000;
	if (g->have < g->disks)
		sc += 500;
	return sc;
}

/* the title a dump belongs to: its folder and its name without any
 * [...] tag and without its disk number, lower case */
static void title_key(const GL_GAME *g, char *out, int n)
{
	char tmp[GL_PATHLEN], *o;
	const char *p;
	int depth = 0;

	set_key(g->path, tmp, (int) sizeof(tmp));	/* no extension, no disk no. */
	o = out;
	for (p = tmp; *p && o < out + n - 1; p++)
	{
		if (*p == '[')
			depth++;
		else if (*p == ']' && depth)
			depth--;
		else if (!depth)
			*o++ = *p;
	}
	while (o > out && o[-1] == ' ')
		o--;
	*o = '\0';
}

typedef struct
{
	char *key;
	long  i;
	long  score;
} GKEY;

static int gkey_cmp(const void *a, const void *b)
{
	const GKEY *x = (const GKEY *) a, *y = (const GKEY *) b;
	int c = strcmp(x->key, y->key);

	if (c)
		return c;
	if (x->score != y->score)
		return x->score < y->score ? -1 : 1;
	return (int) strlen(games[x->i].path) - (int) strlen(games[y->i].path);
}

static void mirror(GL_GAME *g)
{
	GL_VER *v = &g->ver[g->cur];

	g->path = v->path;
	g->tags = v->tags;
	g->ste = v->ste;
	g->disks = v->disks;
	g->have = v->have;
}

void gl_set_version(long i, short v)
{
	if (i < 0 || i >= ngames || v < 0 || v >= games[i].nver)
		return;
	games[i].cur = v;
	mirror(&games[i]);
}

/*
 * The scan found one entry per dump; make it one per title, each with its
 * versions. Strings move from the old entries to the new ones, none are
 * copied. 0 = done, -1 = out of memory (the list is then left as it was,
 * one card per dump, every entry a title of one version).
 */
static int group_versions(void)
{
	GKEY *k;
	GL_GAME *ng;
	long i, j, nt = 0;
	char key[GL_PATHLEN];

	if (ngames == 0)
		return 0;
	k = (GKEY *) calloc((size_t) ngames, sizeof(GKEY));
	if (!k)
		return -1;
	for (i = 0; i < ngames; i++)
	{
		title_key(&games[i], key, (int) sizeof(key));
		k[i].key = dupstr(key);
		k[i].i = i;
		k[i].score = ver_score(&games[i]);
		if (!k[i].key)
		{
			while (i--)
				free(k[i].key);
			free(k);
			return -1;
		}
	}
	qsort(k, (size_t) ngames, sizeof(GKEY), gkey_cmp);
	for (i = 0; i < ngames; i++)
		if (i == 0 || strcmp(k[i].key, k[i - 1].key))
			nt++;
	ng = (GL_GAME *) calloc((size_t) nt, sizeof(GL_GAME));
	if (!ng)
	{
		for (i = 0; i < ngames; i++)
			free(k[i].key);
		free(k);
		return -1;
	}
	nt = 0;
	for (i = 0; i < ngames; i = j)
	{
		GL_GAME *t = &ng[nt];
		long nv;

		for (j = i + 1; j < ngames && !strcmp(k[j].key, k[i].key); j++)
			;
		nv = j - i;
		t->ver = (GL_VER *) calloc((size_t) nv, sizeof(GL_VER));
		if (!t->ver)
		{
			/* keep going with the first version only */
			nv = 1;
			t->ver = (GL_VER *) calloc(1, sizeof(GL_VER));
		}
		if (!t->ver)
			break;				/* nothing left: stop here */
		t->nver = (short) nv;
		for (nv = 0; nv < t->nver; nv++)
		{
			GL_GAME *src = &games[k[i + nv].i];

			t->ver[nv].path = src->path;
			t->ver[nv].tags = src->tags;
			t->ver[nv].ste = src->ste;
			t->ver[nv].disks = src->disks;
			t->ver[nv].have = src->have;
			src->path = src->tags = NULL;
			if (nv == 0)
			{
				t->title = src->title;
				t->dir = src->dir;
				src->title = src->dir = NULL;
			}
			if (!t->art && src->art)
			{
				t->art = src->art;		/* the best version's picture, else any */
				src->art = NULL;
			}
		}
		t->cur = 0;
		mirror(t);
		nt++;
	}
	for (i = 0; i < ngames; i++)
	{
		free(games[i].path);
		free(games[i].tags);
		free(games[i].title);
		free(games[i].dir);
		free(games[i].art);
		free(k[i].key);
	}
	free(k);
	free(games);
	games = ng;
	ngames = capgames = nt;
	nwith = 0;
	for (i = 0; i < ngames; i++)
		if (games[i].art)
			nwith++;
	return 0;
}

long gl_scan(const char *root, int maxdepth)
{
	char r[GL_PATHLEN];
	size_t n;
	DIR *d;
	long i;
	char od[GL_PATHLEN];

	gl_free();
	strncpy(r, root, sizeof(r) - 1);
	r[sizeof(r) - 1] = '\0';
	n = strlen(r);
	while (n > 3 && (r[n - 1] == '\\' || r[n - 1] == '/'))
		r[--n] = '\0';
	if (n == 3 && r[2] == '\\')		/* "Z:\" -> "Z:", so "Z:\x" joins */
		r[2] = '\0';

	if (r[0] && r[1] == ':' && !r[2])
		sprintf(od, "%s%c", r, SEP);
	else
		strcpy(od, r);
	d = opendir(od);
	if (!d)
		return -1;
	closedir(d);

	walk(r, "", maxdepth, 0);

	/*
	 * Pictures can also live higher up: games-share\ART serves a games
	 * folder of Z:\Extra\Games as well as Z:\ itself. Every ART folder
	 * from the games folder's parent up to the root of its drive is read
	 * too, nearest first - the games folder's own ART was read above, so
	 * it wins a tie.
	 */
	{
		char up[GL_PATHLEN], art[GL_PATHLEN];
		char *cut;

		strcpy(up, r);
		while ((cut = strrchr(up, SEP)) != NULL)
		{
			static const char *nm[2] = { "ART", "art" };
			int k;

			*cut = '\0';
			for (k = 0; k < 2; k++)
			{
				DIR *ad;

				if (strlen(up) + 6 >= sizeof(art))
					break;
				sprintf(art, "%s%c%s", up[0] ? up : "", SEP, nm[k]);
				if ((ad = opendir(art)) != NULL)
				{
					closedir(ad);
					walk(art, "ART", 0, 1);
					break;
				}
			}
			if (up[0] && up[1] == ':' && !up[2])
				break;			/* "Z:" - the drive's root is done */
		}
	}
	if (narts > 1)
		qsort(arts, (size_t) narts, sizeof(ARTENT), art_cmp);
	for (i = 0; i < ngames; i++)
	{
		attach_art(&games[i]);
		if (games[i].art)
			nwith++;
	}
	/* each game's disks on hand: its disk 1 and each other number found */
	if (nextra > 1)
		qsort(extras, (size_t) nextra, sizeof(EXTRA), extra_cmp);
	for (i = 0; i < ngames && nextra; i++)
	{
		games[i].have = disks_here(games[i].path);
		if (games[i].disks < games[i].have)
			games[i].disks = games[i].have;
	}
	free_extra();
	if (group_versions() != 0)
	{
		/* out of memory grouping: one version per entry, as found */
		for (i = 0; i < ngames; i++)
			if (!games[i].ver && (games[i].ver = (GL_VER *) calloc(1, sizeof(GL_VER))) != NULL)
			{
				games[i].ver[0].path = games[i].path;
				games[i].ver[0].tags = games[i].tags;
				games[i].ver[0].ste = games[i].ste;
				games[i].ver[0].disks = games[i].disks;
				games[i].ver[0].have = games[i].have;
				games[i].nver = 1;
			}
	}
	if (ngames > 1)
		qsort(games, (size_t) ngames, sizeof(GL_GAME), game_cmp);

	/* the pictures are attached; the index is not needed any more */
	for (i = 0; i < narts; i++)
	{
		free(arts[i].key);
		free(arts[i].path);
	}
	free(arts);
	arts = NULL;
	narts = caparts = 0;
	return ngames;
}

void gl_free(void)
{
	long i;

	for (i = 0; i < ngames; i++)
	{
		if (games[i].ver)
		{
			short v;

			for (v = 0; v < games[i].nver; v++)
			{
				free(games[i].ver[v].path);
				free(games[i].ver[v].tags);
			}
			free(games[i].ver);
		}
		else
		{
			free(games[i].path);	/* mid-scan: not grouped yet */
			free(games[i].tags);
		}
		free(games[i].title);
		free(games[i].dir);
		free(games[i].art);
	}
	free(games);
	games = NULL;
	ngames = capgames = 0;
	nwith = 0;
	for (i = 0; i < narts; i++)
	{
		free(arts[i].key);
		free(arts[i].path);
	}
	free(arts);
	arts = NULL;
	narts = caparts = 0;
	for (i = 0; i < ndirs; i++)
		free(dirs[i].path);
	free(dirs);
	dirs = NULL;
	ndirs = capdirs = 0;
	free_extra();
}

/* ------------------------------------------------------------ index ---- */
/*
 * The scan, saved. Text, one record a line, fields split by TABs (no file
 * name has one):
 *
 *   PSGAMES-INDEX 3
 *   R <depth>\t<root>
 *   D <mtime>\t<folder>          every folder the scan opened
 *   T <versions>\t<title>\t<dir>\t<art or ->   a title, then its versions:
 *   V <ste> <disks> <have>\t<path>\t<tags>         best first
 *
 * gl_load_index() takes it only if root and depth are the ones asked for
 * and every D folder still has its time; otherwise it returns -1 and the
 * caller scans (and saves again).
 */
static int write_index(const char *file, const char *root, int depth)
{
	FILE *f = fopen(file, "w");
	long i;

	if (!f)
		return -1;
	fprintf(f, "PSGAMES-INDEX 3\n");
	fprintf(f, "R %d\t%s\n", depth, root);
	for (i = 0; i < ndirs; i++)
		fprintf(f, "D %ld\t%s\n", dirs[i].mtime, dirs[i].path);
	for (i = 0; i < ngames; i++)
	{
		const GL_GAME *g = &games[i];
		short v;

		fprintf(f, "T %d\t%s\t%s\t%s\n", (int) g->nver, g->title, g->dir,
		        g->art ? g->art : "-");
		for (v = 0; v < g->nver; v++)
			fprintf(f, "V %d %d %d\t%s\t%s\n", (int) g->ver[v].ste, (int) g->ver[v].disks,
			        (int) g->ver[v].have, g->ver[v].path, g->ver[v].tags);
	}
	if (fclose(f) != 0)
		return -1;
	return 0;
}

/*
 * The index usually lives IN the games folder, and creating a file there
 * changes that folder's time - which would make the index look out of
 * date at the very next start. So: write it, look at the folders' times
 * again, and if writing it moved one, write it once more with the new
 * time. Rewriting a file that is already there does not touch its
 * folder's time, so the second write is the last.
 */
int gl_save_index(const char *file, const char *root, int depth)
{
	int pass;

	for (pass = 0; pass < 2; pass++)
	{
		int moved = 0;
		long i;

		if (write_index(file, root, depth) != 0)
			return -1;
		for (i = 0; i < ndirs; i++)
		{
			struct stat st;

			if (stat(dirs[i].path, &st) == 0 && (long) st.st_mtime != dirs[i].mtime)
			{
				dirs[i].mtime = (long) st.st_mtime;
				moved = 1;
			}
		}
		if (!moved)
			return 0;
	}
	return 0;
}

/* split s at TABs into at most n fields, in place */
static int fields(char *s, char **f, int n)
{
	int k = 0;

	while (k < n)
	{
		f[k++] = s;
		s = strchr(s, '\t');
		if (!s)
			break;
		*s++ = '\0';
	}
	return k;
}

long gl_load_index(const char *file, const char *root, int depth)
{
	FILE *f;
	static char line[4 * GL_PATHLEN];
	int ok = 0, have_root = 0, want_v = 0;

	gl_free();
	f = fopen(file, "r");
	if (!f)
		return -1;
	if (!fgets(line, sizeof(line), f) || strncmp(line, "PSGAMES-INDEX 3", 15))
	{
		fclose(f);
		return -1;
	}
	ok = 1;
	while (ok && fgets(line, sizeof(line), f))
	{
		char *fl[6];
		size_t l = strlen(line);

		while (l && (line[l - 1] == '\n' || line[l - 1] == '\r'))
			line[--l] = '\0';
		if (line[0] == 'R' && line[1] == ' ')
		{
			if (fields(line + 2, fl, 2) != 2 || atoi(fl[0]) != depth || !ieq(fl[1], root))
				ok = 0;
			have_root = 1;
		}
		else if (line[0] == 'D' && line[1] == ' ')
		{
			struct stat st;

			if (fields(line + 2, fl, 2) != 2 || stat(fl[1], &st) != 0 ||
			    (long) st.st_mtime != atol(fl[0]))
				ok = 0;			/* that folder changed: scan */
			else
				dir_add(fl[1], atol(fl[0]));
		}
		else if (line[0] == 'T' && line[1] == ' ')
		{
			GL_GAME *g;
			int nv;

			if (fields(line + 2, fl, 4) != 4 || (nv = atoi(fl[0])) < 1 || nv > 999)
			{
				ok = 0;
				break;
			}
			if (ngames >= capgames)
			{
				long nc = capgames ? capgames * 2 : 128;
				GL_GAME *n = (GL_GAME *) realloc(games, (size_t) nc * sizeof(GL_GAME));

				if (!n)
				{
					ok = 0;
					break;
				}
				games = n;
				capgames = nc;
			}
			g = &games[ngames];
			memset(g, 0, sizeof(*g));
			g->ver = (GL_VER *) calloc((size_t) nv, sizeof(GL_VER));
			g->title = dupstr(fl[1]);
			g->dir = dupstr(fl[2]);
			g->art = strcmp(fl[3], "-") ? dupstr(fl[3]) : NULL;
			ngames++;			/* counted now, so gl_free frees it */
			if (!g->ver || !g->title || !g->dir)
			{
				ok = 0;
				break;
			}
			if (g->art)
				nwith++;
			want_v = nv;
		}
		else if (line[0] == 'V' && line[1] == ' ')
		{
			GL_GAME *g = ngames ? &games[ngames - 1] : NULL;
			GL_VER *v;
			int ste = 0, nd = 1, hv = 1;

			if (!g || g->nver >= want_v || fields(line + 2, fl, 3) != 3 ||
			    sscanf(fl[0], "%d %d %d", &ste, &nd, &hv) != 3)
			{
				ok = 0;
				break;
			}
			v = &g->ver[g->nver];
			v->path = dupstr(fl[1]);
			v->tags = dupstr(fl[2]);
			v->ste = (short) ste;
			v->disks = (short) nd;
			v->have = (short) hv;
			g->nver++;
			if (!v->path || !v->tags)
			{
				ok = 0;
				break;
			}
			if (g->nver == 1)
				mirror(g);
		}
	}
	/* every title got all its versions */
	{
		long i;

		for (i = 0; ok && i < ngames; i++)
			if (games[i].nver < 1)
				ok = 0;
		if (ok && ngames && games[ngames - 1].nver != want_v)
			ok = 0;
	}
	fclose(f);
	if (!ok || !have_root || ndirs == 0)
	{
		gl_free();
		return -1;
	}
	return ngames;
}

long gl_count(void)     { return ngames; }
long gl_with_art(void)  { return nwith; }

const GL_GAME *gl_game(long i)
{
	return (i >= 0 && i < ngames) ? &games[i] : NULL;
}

long gl_find_letter(long from, char c)
{
	long i, k;

	if (ngames <= 0)
		return -1;
	c = (char) toupper((unsigned char) c);
	for (k = 1; k <= ngames; k++)
	{
		i = (from + k) % ngames;
		if (i < 0)
			i += ngames;
		if (toupper((unsigned char) games[i].title[0]) == c)
			return i;
	}
	return -1;
}

long gl_find_path(const char *path)
{
	long i;
	short v;

	for (i = 0; i < ngames; i++)
		for (v = 0; v < games[i].nver; v++)
			if (ieq(games[i].ver[v].path, path))
			{
				gl_set_version(i, v);
				return i;
			}
	return -1;
}

/* ---------------------------------------------------------- pictures --- */
/*
 * ST palette word -> 8 bit channels. A plain ST palette has three bits a
 * gun and 7 is full; an STE one has a fourth bit, which is the LOW one,
 * and 15 is full. Which it is goes for the whole palette: one entry with
 * a fourth bit set makes it an STE picture.
 */
static void st_colour(unsigned short w, int ste, unsigned char *rgb)
{
	int c;

	for (c = 0; c < 3; c++)
	{
		unsigned v = (w >> (8 - 4 * c)) & 15;

		if (ste)
			rgb[c] = (unsigned char) ((((v & 7) << 1) | ((v >> 3) & 1)) * 17);
		else
			rgb[c] = (unsigned char) ((v & 7) * 255 / 7);
	}
}

unsigned char *gl_decode_st(const unsigned char *buf, long n, int neo, int *w, int *h)
{
	const unsigned char *pal, *img;
	unsigned char lut[16][3], *out, *o;
	unsigned res;
	int x, y, i, ste;

	if (n < (neo ? 128L + 32000L : 34L + 32000L))
		return NULL;
	res = neo ? ((unsigned) buf[2] << 8 | buf[3]) : ((unsigned) buf[0] << 8 | buf[1]);
	if (res != 0)			/* low resolution only */
		return NULL;
	pal = buf + (neo ? 4 : 2);
	img = buf + (neo ? 128 : 34);
	ste = 0;
	for (i = 0; i < 16; i++)
		if (pal[i * 2] & 0x08 || pal[i * 2 + 1] & 0x88)
			ste = 1;
	for (i = 0; i < 16; i++)
		st_colour((unsigned short) (pal[i * 2] << 8 | pal[i * 2 + 1]), ste, lut[i]);

	out = (unsigned char *) gl_malloc(320L * 200L * 3L);
	if (!out)
		return NULL;
	o = out;
	for (y = 0; y < 200; y++)
		for (x = 0; x < 320; x++)
		{
			const unsigned char *grp = img + (long) y * 160 + (x >> 4) * 8;
			int bit = 15 - (x & 15), c = 0, p;

			for (p = 0; p < 4; p++)
			{
				unsigned wd = (unsigned) grp[p * 2] << 8 | grp[p * 2 + 1];

				c |= ((wd >> bit) & 1) << p;
			}
			*o++ = lut[c][0];
			*o++ = lut[c][1];
			*o++ = lut[c][2];
		}
	*w = 320;
	*h = 200;
	return out;
}

static unsigned char *load_file(const char *path, long *n)
{
	FILE *f = fopen(path, "rb");
	unsigned char *b;
	long sz;

	if (!f)
		return NULL;
	fseek(f, 0L, SEEK_END);
	sz = ftell(f);
	fseek(f, 0L, SEEK_SET);
	if (sz <= 0 || sz > 64L * 1024L)	/* a .PI1/.NEO is ~32 KB */
	{
		fclose(f);
		return NULL;
	}
	b = (unsigned char *) malloc((size_t) sz);
	if (b && fread(b, 1, (size_t) sz, f) != (size_t) sz)
	{
		free(b);
		b = NULL;
	}
	fclose(f);
	*n = sz;
	return b;
}

unsigned char *gl_load_rgb(const char *path, int *w, int *h, int *aspect)
{
	const char *e = ext_of(path);
	int comp;

	*aspect = 100;
	if (ieq(e, "pi1") || ieq(e, "neo"))
	{
		long n = 0;
		unsigned char *b = load_file(path, &n), *rgb;

		if (!b)
			return NULL;
		rgb = gl_decode_st(b, n, ieq(e, "neo"), w, h);
		free(b);
		if (rgb)
			*aspect = 120;		/* 320x200 on a 4:3 screen */
		return rgb;
	}
	if (!stbi_info(path, w, h, &comp))
		return NULL;
	if (*w <= 0 || *h <= 0 || *w > MAXIMG_EDGE || *h > MAXIMG_EDGE)
		return NULL;
	return stbi_load(path, w, h, &comp, 3);
}

void gl_free_rgb(unsigned char *p)
{
	gl_mfree(p);			/* stbi_image_free() is the same */
}

/* -------------------------------------------------------------- scale --- */
/*
 * Box filter, separable: every source pixel lands in exactly one output
 * pixel per axis when shrinking, so a cover keeps its detail instead of
 * aliasing; growing (a 320x200 .PI1 onto a 600 line card) repeats pixels,
 * which is what an ST picture wants anyway.
 */
static void spans(int s, int d, int *a, int *b)
{
	int i;

	for (i = 0; i < d; i++)
	{
		a[i] = (int) ((long) i * s / d);
		b[i] = (int) ((long) (i + 1) * s / d);
		if (b[i] <= a[i])
			b[i] = a[i] + 1;
		if (b[i] > s)
			b[i] = s;
		if (a[i] >= s)
			a[i] = s - 1;
	}
}

void gl_scale(const unsigned char *src, int sw, int sh,
              unsigned char *dst, int dw, int dh)
{
	int *xa, *xb, *ya, *yb, x, y, i, j;
	unsigned char *tmp;

	if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
		return;
	xa = (int *) gl_malloc(sizeof(int) * (size_t) (2 * dw + 2 * dh));
	tmp = (unsigned char *) gl_malloc((size_t) dw * (size_t) sh * 3);
	if (!xa || !tmp)
	{
		gl_mfree(xa);
		gl_mfree(tmp);
		return;
	}
	xb = xa + dw;
	ya = xb + dw;
	yb = ya + dh;
	spans(sw, dw, xa, xb);
	spans(sh, dh, ya, yb);

	/* across: sh rows of dw */
	for (y = 0; y < sh; y++)
	{
		const unsigned char *s = src + (long) y * sw * 3;
		unsigned char *t = tmp + (long) y * dw * 3;

		for (x = 0; x < dw; x++)
		{
			unsigned long r = 0, g = 0, b = 0;
			int n = xb[x] - xa[x];

			for (i = xa[x]; i < xb[x]; i++)
			{
				r += s[i * 3];
				g += s[i * 3 + 1];
				b += s[i * 3 + 2];
			}
			t[x * 3]     = (unsigned char) ((r + (unsigned) n / 2) / (unsigned) n);
			t[x * 3 + 1] = (unsigned char) ((g + (unsigned) n / 2) / (unsigned) n);
			t[x * 3 + 2] = (unsigned char) ((b + (unsigned) n / 2) / (unsigned) n);
		}
	}
	/* down: dh rows */
	for (y = 0; y < dh; y++)
	{
		unsigned char *d = dst + (long) y * dw * 3;
		int n = yb[y] - ya[y];

		for (x = 0; x < dw * 3; x++)
		{
			unsigned long acc = 0;

			for (j = ya[y]; j < yb[y]; j++)
				acc += tmp[(long) j * dw * 3 + x];
			d[x] = (unsigned char) ((acc + (unsigned) n / 2) / (unsigned) n);
		}
	}
	gl_mfree(tmp);
	gl_mfree(xa);
}

void gl_fit_size(int sw, int sh, int aspect, int bw, int bh, int *fw, int *fh)
{
	long eh = (long) sh * aspect / 100;	/* the height it is shown at */

	if (sw <= 0 || eh <= 0 || bw <= 0 || bh <= 0)
	{
		*fw = *fh = 0;
		return;
	}
	if ((long) sw * bh >= eh * bw)		/* wider than the box */
	{
		*fw = bw;
		*fh = (int) (eh * bw / sw);
	}
	else
	{
		*fh = bh;
		*fw = (int) ((long) sw * bh / eh);
	}
	if (*fw < 1) *fw = 1;
	if (*fh < 1) *fh = 1;
}

static void put_px(unsigned char *p, int planes, long rgb)
{
	unsigned r = (unsigned) (rgb >> 16) & 0xff;
	unsigned g = (unsigned) (rgb >> 8) & 0xff;
	unsigned b = (unsigned) rgb & 0xff;

	if (planes == 16)
	{
		unsigned v = ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3);

		p[0] = (unsigned char) (v >> 8);
		p[1] = (unsigned char) v;
	}
	else
	{
		p[0] = 0;
		p[1] = (unsigned char) r;
		p[2] = (unsigned char) g;
		p[3] = (unsigned char) b;
	}
}

void gl_card_dev(void *dst, int cw, int ch, int planes, long card,
                 const void *pic, int pw, int ph, long ring, int ringw)
{
	int bpp = planes == 16 ? 2 : 4;
	unsigned char *row = (unsigned char *) dst;
	const unsigned char *src = (const unsigned char *) pic;
	int ox = (cw - pw) / 2, oy = (ch - ph) / 2, x, y;
	unsigned char cpx[4], rpx[4];

	put_px(cpx, planes, card);
	put_px(rpx, planes, ring < 0 ? card : ring);
	if (pw > cw) pw = cw;
	if (ph > ch) ph = ch;
	for (y = 0; y < ch; y++, row += (long) cw * bpp)
	{
		int py = y - oy;
		int edge = ring >= 0 && (y < ringw || y >= ch - ringw);

		for (x = 0; x < cw; x++)
		{
			const unsigned char *c = cpx;

			if (ring >= 0 && (edge || x < ringw || x >= cw - ringw))
				c = rpx;
			else if (src && py >= 0 && py < ph && x >= ox && x < ox + pw)
			{
				/* the picture's row in one go, then on past it */
				memcpy(row + (long) x * bpp, src + ((long) py * pw + (x - ox)) * bpp,
				       (size_t) pw * bpp);
				x += pw - 1;
				continue;
			}
			memcpy(row + (long) x * bpp, c, (size_t) bpp);
		}
	}
}

void gl_card(void *dst, int cw, int ch, int planes, long card,
             const unsigned char *rgb, int pw, int ph,
             long ring, int ringw)
{
	int bpp = planes == 16 ? 2 : 4;
	unsigned char *row = (unsigned char *) dst;
	int ox = (cw - pw) / 2, oy = (ch - ph) / 2, x, y;

	for (y = 0; y < ch; y++, row += (long) cw * bpp)
	{
		int py = y - oy;

		for (x = 0; x < cw; x++)
		{
			long c = card;
			int px = x - ox;

			if (ring >= 0 && (x < ringw || y < ringw ||
			                  x >= cw - ringw || y >= ch - ringw))
				c = ring;
			else if (rgb && px >= 0 && px < pw && py >= 0 && py < ph)
			{
				const unsigned char *s = rgb + ((long) py * pw + px) * 3;

				c = (long) s[0] << 16 | (long) s[1] << 8 | s[2];
			}
			put_px(row + x * bpp, planes, c);
		}
	}
}
