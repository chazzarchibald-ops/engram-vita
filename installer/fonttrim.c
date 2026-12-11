// A TrueType font trimmed to the letters the home screen shows (fonttrim.h).
#include "fonttrim.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>

#include "files.h"
#include "gfonts.h"

// ---- Big-endian reads and writes, bounds checked by the callers ----

static uint32_t rd16(const unsigned char *p) {
	return (uint32_t)p[0] << 8 | p[1];
}
static int32_t rds16(const unsigned char *p) {
	return (int16_t)rd16(p);
}
static uint32_t rd32(const unsigned char *p) {
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void wr16(unsigned char *p, uint32_t v) {
	p[0] = (unsigned char)(v >> 8);
	p[1] = (unsigned char)v;
}
static void wr32(unsigned char *p, uint32_t v) {
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

// ---- The letters kept: Google Fonts' "latin" range, no control characters ----

static const uint16_t WANT_RANGES[][2] = {
    {0x0020, 0x007E}, {0x00A0, 0x00FF}, {0x0131, 0x0131}, {0x0152, 0x0153}, {0x02BB, 0x02BC},
    {0x02C6, 0x02C6}, {0x02DA, 0x02DA}, {0x02DC, 0x02DC}, {0x0304, 0x0304}, {0x0308, 0x0308},
    {0x0329, 0x0329}, {0x2000, 0x206F}, {0x20AC, 0x20AC}, {0x2122, 0x2122}, {0x2191, 0x2191},
    {0x2193, 0x2193}, {0x2212, 0x2212}, {0x2215, 0x2215}, {0xFEFF, 0xFEFF}, {0xFFFD, 0xFFFD},
};
#define WANT_RANGE_COUNT (int)(sizeof(WANT_RANGES) / sizeof(WANT_RANGES[0]))
#define WANT_MAX 512

// ---- Tables ----

typedef struct {
	char tag[4];
	const unsigned char *data;
	uint32_t len;
} Table;

#define TABLES_MAX 64

static const Table *find_table(const Table *t, int n, const char *tag) {
	for (int i = 0; i < n; i++)
		if (!memcmp(t[i].tag, tag, 4))
			return &t[i];
	return NULL;
}

// ---- cmap lookups: full Unicode format 12 first, then BMP format 4 ----

typedef struct {
	const unsigned char *cmap;
	uint32_t len, off;
	int format;
} Cmap;

static bool cmap_pick(const unsigned char *cmap, uint32_t len, Cmap *out) {
	static const struct {
		uint16_t pid, eid;
		int format;
	} ORDER[] = {{3, 10, 12}, {0, 6, 12}, {0, 4, 12}, {3, 1, 4}, {0, 3, 4}, {0, 2, 4}, {0, 1, 4}, {0, 0, 4}};
	if (len < 4)
		return false;
	uint32_t n = rd16(cmap + 2);
	if (4 + 8 * n > len)
		return false;
	for (unsigned k = 0; k < sizeof(ORDER) / sizeof(ORDER[0]); k++) {
		// The last record with this platform and encoding, as the reference's dict keeps.
		uint32_t off = 0;
		bool have = false;
		for (uint32_t i = 0; i < n; i++) {
			const unsigned char *r = cmap + 4 + 8 * i;
			uint32_t o = rd32(r + 4);
			if (o + 4 > len)
				continue;
			if (rd16(r) == ORDER[k].pid && rd16(r + 2) == ORDER[k].eid) {
				off = o;
				have = true;
			}
		}
		if (!have || (int)rd16(cmap + off) != ORDER[k].format)
			continue;
		if (ORDER[k].format == 12 && (off + 16 > len || off + 16 + 12 * rd32(cmap + off + 12) > len))
			continue;
		if (ORDER[k].format == 4 && (off + 14 > len || off + 16 + 4 * rd16(cmap + off + 6) > len))
			continue;
		out->cmap = cmap;
		out->len = len;
		out->off = off;
		out->format = ORDER[k].format;
		return true;
	}
	return false;
}

static uint32_t cmap_glyph(const Cmap *c, uint32_t code) {
	const unsigned char *m = c->cmap;
	uint32_t off = c->off;
	if (c->format == 12) {
		uint32_t groups = rd32(m + off + 12);
		for (uint32_t k = 0; k < groups; k++) {
			const unsigned char *g = m + off + 16 + 12 * k;
			uint32_t s = rd32(g), e = rd32(g + 4);
			if (s <= code && code <= e)
				return rd32(g + 8) + (code - s);
		}
		return 0;
	}
	if (code > 0xFFFF)
		return 0;
	uint32_t seg2 = rd16(m + off + 6), seg = seg2 / 2;
	uint32_t ends = off + 14, starts = ends + seg2 + 2, deltas = starts + seg2, ranges = deltas + seg2;
	for (uint32_t k = 0; k < seg; k++) {
		uint32_t e = rd16(m + ends + 2 * k);
		if (code > e)
			continue;
		uint32_t s = rd16(m + starts + 2 * k);
		if (code < s)
			return 0;
		uint32_t d = rd16(m + deltas + 2 * k), ro = rd16(m + ranges + 2 * k);
		if (!ro)
			return (code + d) & 0xFFFF;
		uint32_t a = ranges + 2 * k + ro + 2 * (code - s);
		if (a + 2 > c->len)
			return 0;
		uint32_t g = rd16(m + a);
		return g ? (g + d) & 0xFFFF : 0;
	}
	return 0;
}

// ---- Growing output buffer ----

typedef struct {
	unsigned char *p;
	uint32_t len, cap;
	bool bad;
} Buf;

static unsigned char *buf_add(Buf *b, uint32_t n) {
	if (b->bad)
		return NULL;
	if (b->len + n > b->cap) {
		uint32_t cap = b->cap ? b->cap : 4096;
		while (cap < b->len + n)
			cap *= 2;
		unsigned char *p = realloc(b->p, cap);
		if (!p) {
			b->bad = true;
			return NULL;
		}
		b->p = p;
		b->cap = cap;
	}
	unsigned char *at = b->p + b->len;
	memset(at, 0, n);
	b->len += n;
	return at;
}

static void buf_put(Buf *b, const void *data, uint32_t n) {
	unsigned char *at = buf_add(b, n);
	if (at && n)
		memcpy(at, data, n);
}

static void buf_pad4(Buf *b) {
	buf_add(b, (4 - b->len % 4) % 4);
}

static uint32_t checksum(const unsigned char *p, uint32_t len) {
	uint32_t sum = 0;
	for (uint32_t i = 0; i < len; i += 4) {
		uint32_t v = 0;
		for (int k = 0; k < 4; k++)
			v = v << 8 | (i + k < len ? p[i + k] : 0);
		sum += v;
	}
	return sum;
}

// floor(log2 n), as `while (2 << es) <= n: es += 1`
static uint32_t log2_floor(uint32_t n) {
	uint32_t es = 0;
	while ((2u << es) <= n)
		es++;
	return es;
}

// ---- A composite glyph's components: each step gives the component's index offset ----

// The offset after this component's arguments and transform, or 0 if it runs past end.
static uint32_t component_next(const unsigned char *g, uint32_t p, uint32_t end, uint32_t *flags) {
	if (p + 4 > end)
		return 0;
	*flags = rd16(g + p);
	uint32_t q = p + 4 + ((*flags & 1) ? 4 : 2);
	if (*flags & 8)
		q += 2;
	else if (*flags & 0x40)
		q += 4;
	else if (*flags & 0x80)
		q += 8;
	return q <= end ? q : 0;
}

static void say(char *why, int why_len, const char *text) {
	if (why && why_len > 0)
		snprintf(why, why_len, "%s", text);
}

// ---- Trimming ----

unsigned char *font_trim(const unsigned char *font, int len, int *out_len, char *why, int why_len) {
	*out_len = 0;
	if (len < 12) {
		say(why, why_len, "too short to be a font");
		return NULL;
	}
	uint32_t ver = rd32(font);
	if (ver != 0x00010000 && ver != 0x74727565) {
		say(why, why_len, ver == 0x4F54544F ? "CFF outlines (.otf): kept whole" : "not a TrueType font");
		return NULL;
	}
	int nt = (int)rd16(font + 4);
	if (nt > TABLES_MAX || 12 + 16 * nt > len) {
		say(why, why_len, "its table list is damaged");
		return NULL;
	}
	Table tables[TABLES_MAX];
	int count = 0;
	for (int i = 0; i < nt; i++) {
		const unsigned char *r = font + 12 + 16 * i;
		uint32_t off = rd32(r + 8), tlen = rd32(r + 12);
		if (off > (uint32_t)len || tlen > (uint32_t)len - off) {
			say(why, why_len, "a table runs past its end");
			return NULL;
		}
		// A tag twice: the last one counts, as in the reference.
		Table *t = (Table *)find_table(tables, count, (const char *)r);
		if (!t)
			t = &tables[count++];
		memcpy(t->tag, r, 4);
		t->data = font + off;
		t->len = tlen;
	}
	static const char *NEEDED[] = {"head", "maxp", "cmap", "loca", "glyf", "hhea", "hmtx"};
	for (int i = 0; i < 7; i++)
		if (!find_table(tables, count, NEEDED[i])) {
			snprintf(why, why_len, "it has no %s table", NEEDED[i]);
			return NULL;
		}
	const Table *head = find_table(tables, count, "head"), *maxp = find_table(tables, count, "maxp");
	const Table *loca = find_table(tables, count, "loca"), *glyf = find_table(tables, count, "glyf");
	const Table *hhea = find_table(tables, count, "hhea"), *hmtx = find_table(tables, count, "hmtx");
	if (head->len < 54 || maxp->len < 6 || hhea->len < 36) {
		say(why, why_len, "its head, maxp or hhea table is short");
		return NULL;
	}
	uint32_t ng = rd16(maxp->data + 4);
	bool long_loca = rds16(head->data + 50) == 1;
	if (loca->len < (long_loca ? 4 : 2) * (ng + 1)) {
		say(why, why_len, "its loca table is short");
		return NULL;
	}
	uint32_t *offs = malloc(sizeof(uint32_t) * (ng + 1));
	int32_t *newid = malloc(sizeof(int32_t) * (ng + 1));
	uint32_t *order = malloc(sizeof(uint32_t) * (ng + 1));
	uint32_t *todo = malloc(sizeof(uint32_t) * (ng + 1));
	uint16_t *codes = malloc(sizeof(uint16_t) * WANT_MAX), *gids = malloc(sizeof(uint16_t) * WANT_MAX);
	Buf out = {0}, gl = {0}, lo = {0}, mt = {0}, cm = {0}, kn = {0};
	unsigned char *result = NULL, *os2_copy = NULL;
	if (!offs || !newid || !order || !todo || !codes || !gids) {
		say(why, why_len, "not enough memory");
		goto done;
	}
	for (uint32_t k = 0; k <= ng; k++) {
		offs[k] = long_loca ? rd32(loca->data + 4 * k) : 2 * rd16(loca->data + 2 * k);
		if (offs[k] > glyf->len) {
			say(why, why_len, "its glyphs run past their table");
			goto done;
		}
	}
	for (uint32_t k = 0; k < ng; k++)
		if (offs[k + 1] < offs[k]) {
			say(why, why_len, "its glyph offsets go backwards");
			goto done;
		}
	Cmap cmap;
	const Table *cmt = find_table(tables, count, "cmap");
	if (!cmap_pick(cmt->data, cmt->len, &cmap)) {
		say(why, why_len, "it has no Unicode letter map");
		goto done;
	}
	// The wanted letters it has, in order of their codes.
	int npairs = 0;
	for (int r = 0; r < WANT_RANGE_COUNT; r++)
		for (uint32_t c = WANT_RANGES[r][0]; c <= WANT_RANGES[r][1] && npairs < WANT_MAX; c++) {
			uint32_t g = cmap_glyph(&cmap, c);
			if (g > 0 && g < ng) {
				codes[npairs] = (uint16_t)c;
				gids[npairs] = (uint16_t)g;
				npairs++;
			}
		}
	if (!npairs) {
		say(why, why_len, "it has none of the Latin letters");
		goto done;
	}
	// The glyphs kept: .notdef, the letters', and the parts of composite ones.
	for (uint32_t k = 0; k <= ng; k++)
		newid[k] = -1;
	int ntodo = 0;
	newid[0] = 0;
	todo[ntodo++] = 0;
	for (int i = 0; i < npairs; i++)
		if (newid[gids[i]] < 0) {
			newid[gids[i]] = 0;
			todo[ntodo++] = gids[i];
		}
	while (ntodo) {
		uint32_t g = todo[--ntodo];
		uint32_t a = offs[g], b = offs[g + 1];
		if (b - a < 10 || rds16(glyf->data + a) >= 0)
			continue;
		uint32_t p = a + 10, flags = 0;
		for (;;) {
			uint32_t q = component_next(glyf->data, p, b, &flags);
			if (!q) {
				say(why, why_len, "a composite glyph is damaged");
				goto done;
			}
			uint32_t comp = rd16(glyf->data + p + 2);
			if (comp < ng && newid[comp] < 0) {
				newid[comp] = 0;
				todo[ntodo++] = comp;
			}
			p = q;
			if (!(flags & 0x20))
				break;
		}
	}
	uint32_t nn = 0;
	for (uint32_t g = 0; g < ng; g++)
		if (newid[g] >= 0) {
			newid[g] = (int32_t)nn;
			order[nn++] = g;
		}
	// glyf and loca, with the components renumbered
	for (uint32_t i = 0; i < nn; i++) {
		uint32_t g = order[i], a = offs[g], b = offs[g + 1];
		unsigned char *at = buf_add(&lo, 4);
		if (at)
			wr32(at, gl.len);
		uint32_t start = gl.len;
		buf_put(&gl, glyf->data + a, b - a);
		if (!gl.bad && b - a >= 10 && rds16(glyf->data + a) < 0) {
			uint32_t p = 10, flags = 0;
			for (;;) {
				uint32_t q = component_next(gl.p + start, p, b - a, &flags);
				if (!q)
					break; // checked above
				uint32_t comp = rd16(gl.p + start + p + 2);
				wr16(gl.p + start + p + 2, comp < ng && newid[comp] >= 0 ? (uint32_t)newid[comp] : 0);
				p = q;
				if (!(flags & 0x20))
					break;
			}
		}
		buf_pad4(&gl);
	}
	unsigned char *at = buf_add(&lo, 4);
	if (at)
		wr32(at, gl.len);
	// hmtx, every glyph with its own advance
	uint32_t nhm = rd16(hhea->data + 34);
	if (nhm < 1 || 4 * nhm > hmtx->len) {
		say(why, why_len, "its hmtx table is damaged");
		goto done;
	}
	for (uint32_t i = 0; i < nn; i++) {
		uint32_t g = order[i];
		unsigned char *m = buf_add(&mt, 4);
		if (!m)
			break;
		if (g < nhm) {
			memcpy(m, hmtx->data + 4 * g, 4);
		} else {
			memcpy(m, hmtx->data + 4 * (nhm - 1), 2);
			uint32_t o = 4 * nhm + 2 * (g - nhm);
			if (o + 2 <= hmtx->len)
				memcpy(m + 2, hmtx->data + o, 2);
		}
	}
	// cmap: one format 4 subtable, for Unicode BMP (0, 3) and Windows (3, 1)
	{
		uint32_t seg_start[WANT_MAX + 1], seg_end[WANT_MAX + 1], seg_gid[WANT_MAX + 1];
		uint32_t n = 0;
		for (int i = 0; i < npairs; i++) {
			uint32_t c = codes[i], g = (uint32_t)newid[gids[i]];
			if (n && c == seg_end[n - 1] + 1 && g == seg_gid[n - 1] + (c - seg_start[n - 1])) {
				seg_end[n - 1] = c;
			} else {
				seg_start[n] = seg_end[n] = c;
				seg_gid[n] = g;
				n++;
			}
		}
		seg_start[n] = seg_end[n] = 0xFFFF;
		n++;
		uint32_t es = log2_floor(n), sr = 2 * (1u << es);
		uint32_t sub_len = 16 + 8 * n;
		unsigned char *p = buf_add(&cm, 4 + 16 + sub_len);
		if (p) {
			wr16(p + 2, 2);
			wr16(p + 4, 0), wr16(p + 6, 3), wr32(p + 8, 20);
			wr16(p + 12, 3), wr16(p + 14, 1), wr32(p + 16, 20);
			unsigned char *s = p + 20;
			wr16(s, 4), wr16(s + 2, sub_len), wr16(s + 4, 0);
			wr16(s + 6, 2 * n), wr16(s + 8, sr), wr16(s + 10, es), wr16(s + 12, 2 * n - sr);
			for (uint32_t k = 0; k < n; k++) {
				bool last = k == n - 1;
				wr16(s + 14 + 2 * k, seg_end[k]);
				wr16(s + 16 + 2 * n + 2 * k, seg_start[k]);
				wr16(s + 16 + 4 * n + 2 * k, last ? 1 : (seg_gid[k] - seg_start[k]) & 0xFFFF);
				// idRangeOffset stays 0
			}
		}
	}
	// kern: version 0, format 0 subtables, the pairs of kept glyphs
	const Table *kern = find_table(tables, count, "kern");
	if (kern && kern->len >= 4 && rd16(kern->data) == 0) {
		const unsigned char *k = kern->data;
		uint32_t n = rd16(k + 2), p = 4, subs = 0;
		buf_add(&kn, 4);
		for (uint32_t s = 0; s < n && !kn.bad; s++) {
			if (p + 6 > kern->len)
				break;
			uint32_t slen = rd16(k + p + 2), cov = rd16(k + p + 4);
			if (cov >> 8 == 0 && p + 14 <= kern->len) {
				uint32_t np = rd16(k + p + 6), kept = 0;
				uint32_t sub_at = kn.len;
				buf_add(&kn, 14);
				for (uint32_t q = 0; q < np; q++) {
					uint32_t a = p + 14 + 6 * q;
					if (a + 6 > kern->len)
						break;
					uint32_t l = rd16(k + a), r = rd16(k + a + 2);
					if (l < ng && r < ng && newid[l] >= 0 && newid[r] >= 0) {
						unsigned char *e = buf_add(&kn, 6);
						if (!e)
							break;
						wr16(e, (uint32_t)newid[l]);
						wr16(e + 2, (uint32_t)newid[r]);
						memcpy(e + 4, k + a + 4, 2);
						kept++;
					}
				}
				if (kept && !kn.bad) {
					uint32_t es = log2_floor(kept), sr = 6 * (1u << es);
					unsigned char *h = kn.p + sub_at;
					wr16(h, 0), wr16(h + 2, 14 + 6 * kept), wr16(h + 4, cov);
					wr16(h + 6, kept), wr16(h + 8, sr), wr16(h + 10, es), wr16(h + 12, 6 * kept - sr);
					subs++;
				} else {
					kn.len = sub_at; // nothing kept: not written
				}
			}
			p += slen ? slen : kern->len;
		}
		if (!kn.bad && subs)
			wr16(kn.p + 2, subs);
		else
			kn.len = 0;
	}
	if (gl.bad || lo.bad || mt.bad || cm.bad || kn.bad) {
		say(why, why_len, "not enough memory");
		goto done;
	}
	// The tables written, in order of their tags.
	static const char *KEEP[] = {"OS/2", "cmap", "cvt ", "fpgm", "gasp", "glyf", "head", "hhea", "hmtx",
	                             "kern", "loca", "maxp", "name", "post", "prep"};
	Table outt[16];
	unsigned char head_copy[64], hhea_copy[64], maxp_copy[64], post_copy[32];
	int no = 0;
	for (int i = 0; i < 15; i++) {
		const Table *t = find_table(tables, count, KEEP[i]);
		Table o;
		memcpy(o.tag, KEEP[i], 4);
		if (!strcmp(KEEP[i], "glyf"))
			o.data = gl.p, o.len = gl.len;
		else if (!strcmp(KEEP[i], "loca"))
			o.data = lo.p, o.len = lo.len;
		else if (!strcmp(KEEP[i], "hmtx"))
			o.data = mt.p, o.len = mt.len;
		else if (!strcmp(KEEP[i], "cmap"))
			o.data = cm.p, o.len = cm.len;
		else if (!strcmp(KEEP[i], "kern")) {
			if (!kn.len)
				continue;
			o.data = kn.p, o.len = kn.len;
		} else if (!t) {
			continue;
		} else if (!strcmp(KEEP[i], "head") && t->len <= sizeof(head_copy)) {
			memcpy(head_copy, t->data, t->len);
			wr32(head_copy + 8, 0);
			wr16(head_copy + 50, 1);
			o.data = head_copy, o.len = t->len;
		} else if (!strcmp(KEEP[i], "hhea") && t->len <= sizeof(hhea_copy)) {
			memcpy(hhea_copy, t->data, t->len);
			wr16(hhea_copy + 34, nn);
			o.data = hhea_copy, o.len = t->len;
		} else if (!strcmp(KEEP[i], "maxp") && t->len <= sizeof(maxp_copy)) {
			memcpy(maxp_copy, t->data, t->len);
			wr16(maxp_copy + 4, nn);
			o.data = maxp_copy, o.len = t->len;
		} else if (!strcmp(KEEP[i], "post") && t->len >= 32) {
			memcpy(post_copy, t->data, 32);
			wr32(post_copy, 0x00030000);
			o.data = post_copy, o.len = 32;
		} else if (!strcmp(KEEP[i], "OS/2") && t->len >= 68) {
			os2_copy = malloc(t->len);
			if (!os2_copy) {
				say(why, why_len, "not enough memory");
				goto done;
			}
			memcpy(os2_copy, t->data, t->len);
			wr16(os2_copy + 64, codes[0]);
			wr16(os2_copy + 66, codes[npairs - 1]);
			o.data = os2_copy, o.len = t->len;
		} else if (!strcmp(KEEP[i], "head") || !strcmp(KEEP[i], "hhea") || !strcmp(KEEP[i], "maxp")) {
			say(why, why_len, "its head, hhea or maxp table is an odd size");
			goto done;
		} else {
			o.data = t->data, o.len = t->len;
		}
		outt[no++] = o;
	}
	// KEEP is in tag order already (byte order: upper case before lower).
	uint32_t es = log2_floor((uint32_t)no), sr = 16 * (1u << es);
	unsigned char *h = buf_add(&out, 12 + 16 * no);
	if (!h) {
		say(why, why_len, "not enough memory");
		goto done;
	}
	wr32(h, 0x00010000), wr16(h + 4, no), wr16(h + 6, sr), wr16(h + 8, es), wr16(h + 10, 16 * no - sr);
	uint32_t head_at = 0;
	for (int i = 0; i < no; i++) {
		uint32_t offset = out.len;
		if (!memcmp(outt[i].tag, "head", 4))
			head_at = offset;
		buf_put(&out, outt[i].data, outt[i].len);
		buf_pad4(&out);
		if (out.bad)
			break;
		unsigned char *r = out.p + 12 + 16 * i;
		memcpy(r, outt[i].tag, 4);
		wr32(r + 4, checksum(outt[i].data, outt[i].len));
		wr32(r + 8, offset);
		wr32(r + 12, outt[i].len);
	}
	if (out.bad || !head_at) {
		say(why, why_len, "not enough memory");
		goto done;
	}
	wr32(out.p + head_at + 8, 0xB1B0AFBAu - checksum(out.p, out.len));
	result = out.p;
	*out_len = (int)out.len;
	out.p = NULL;
done:
	free(offs);
	free(newid);
	free(order);
	free(todo);
	free(codes);
	free(gids);
	free(os2_copy);
	free(out.p);
	free(gl.p);
	free(lo.p);
	free(mt.p);
	free(cm.p);
	free(kn.p);
	return result;
}

// ---- Files ----

static bool name_is_font(const char *name) {
	size_t n = strlen(name);
	if (n < 5)
		return false;
	const char *tail = name + n - 4;
	return !strcasecmp(tail, ".ttf") || !strcasecmp(tail, ".otf");
}

// Which of two file times is later: <0, 0 or >0.
static int time_cmp(const SceDateTime *a, const SceDateTime *b) {
	int av[7] = {a->year, a->month, a->day, a->hour, a->minute, a->second, (int)a->microsecond};
	int bv[7] = {b->year, b->month, b->day, b->hour, b->minute, b->second, (int)b->microsecond};
	for (int i = 0; i < 7; i++)
		if (av[i] != bv[i])
			return av[i] < bv[i] ? -1 : 1;
	return 0;
}

int font_trim_file(const char *file, int *trimmed, char *why, int why_len) {
	char from[160], to[160];
	*trimmed = 0;
	snprintf(from, sizeof(from), GFONT_DIR "/%s", file);
	snprintf(to, sizeof(to), FONT_TRIM_DIR "/%s", file);
	SceIoStat fs, ts;
	if (sceIoGetstat(from, &fs) < 0) {
		say(why, why_len, "the font isn't there");
		return TRIM_ERROR;
	}
	if (sceIoGetstat(to, &ts) >= 0 && ts.st_size > 0 && time_cmp(&ts.st_mtime, &fs.st_mtime) >= 0) {
		*trimmed = (int)ts.st_size;
		return TRIM_DONE; // done before
	}
	// Its first four bytes first: a CFF font or a collection isn't read whole
	// each time just to be left out again.
	SceUID fd = sceIoOpen(from, SCE_O_RDONLY, 0);
	unsigned char magic[4] = {0};
	int got = fd >= 0 ? sceIoRead(fd, magic, 4) : -1;
	if (fd >= 0)
		sceIoClose(fd);
	uint32_t ver = got == 4 ? rd32(magic) : 0;
	if (got == 4 && ver != 0x00010000 && ver != 0x74727565) {
		sceIoRemove(to);
		say(why, why_len, ver == 0x4F54544F ? "CFF outlines (.otf): kept whole" : "not a TrueType font: kept whole");
		return TRIM_WHOLE;
	}
	int len = 0;
	char *data = file_read(from, FONT_TRIM_MAX, &len);
	if (!data) {
		say(why, why_len, "couldn't read it (or it's over 16 MB)");
		return TRIM_ERROR;
	}
	int out_len = 0;
	unsigned char *out = font_trim((const unsigned char *)data, len, &out_len, why, why_len);
	free(data);
	sceIoRemove(to); // an older copy, from a font of that name before
	if (!out)
		return strstr(why, "memory") ? TRIM_ERROR : TRIM_WHOLE;
	if (out_len >= len) {
		free(out);
		say(why, why_len, "it's no smaller trimmed");
		return TRIM_WHOLE;
	}
	sceIoMkdir(FONT_TRIM_DIR, 0777);
	bool ok = file_write_checked(to, (const char *)out, out_len);
	free(out);
	if (!ok) {
		snprintf(why, why_len, "couldn't write it (0x%08X)", (unsigned)file_write_error());
		sceIoRemove(to);
		return TRIM_ERROR;
	}
	*trimmed = out_len;
	return TRIM_DONE;
}

void font_trim_all(int *done, int *failed) {
	*done = *failed = 0;
	char names[GFONT_LIST_MAX * 2][96];
	int n = 0;
	SceUID dir = sceIoDopen(GFONT_DIR);
	if (dir >= 0) {
		SceIoDirent e;
		while (n < GFONT_LIST_MAX * 2) {
			memset(&e, 0, sizeof(e));
			if (sceIoDread(dir, &e) <= 0)
				break;
			if (!SCE_S_ISDIR(e.d_stat.st_mode) && name_is_font(e.d_name) && strlen(e.d_name) < sizeof(names[0]))
				snprintf(names[n++], sizeof(names[0]), "%s", e.d_name);
		}
		sceIoDclose(dir);
	}
	for (int i = 0; i < n; i++) {
		char to[160];
		snprintf(to, sizeof(to), FONT_TRIM_DIR "/%s", names[i]);
		SceIoStat ts;
		bool had = sceIoGetstat(to, &ts) >= 0;
		int trimmed = 0;
		char why[96];
		int r = font_trim_file(names[i], &trimmed, why, sizeof(why));
		if (r == TRIM_DONE && !had)
			(*done)++;
		else if (r == TRIM_ERROR)
			(*failed)++;
	}
	// Trimmed copies whose font has gone.
	dir = sceIoDopen(FONT_TRIM_DIR);
	if (dir < 0)
		return;
	char gone[16][96];
	int ng = 0;
	SceIoDirent e;
	while (ng < 16) {
		memset(&e, 0, sizeof(e));
		if (sceIoDread(dir, &e) <= 0)
			break;
		if (SCE_S_ISDIR(e.d_stat.st_mode) || strlen(e.d_name) >= sizeof(gone[0]))
			continue;
		char from[160];
		snprintf(from, sizeof(from), GFONT_DIR "/%s", e.d_name);
		if (!file_exists(from))
			snprintf(gone[ng++], sizeof(gone[0]), "%s", e.d_name);
	}
	sceIoDclose(dir);
	for (int i = 0; i < ng; i++) {
		char path[160];
		snprintf(path, sizeof(path), FONT_TRIM_DIR "/%s", gone[i]);
		sceIoRemove(path);
	}
}
