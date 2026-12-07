/*
 * Covers for Engram's lock screen player, made in the kernel.
 *
 * Paf, in SceShell, loads a PNG but refuses every JPEG cover (0x80AF2200,
 * with the very options SceShell gives its own icons, 2026-12-02), and
 * SceShell has no memory to decode one itself. The kernel has: here the cover
 * Engram copied out of the song (ur0:data/engram/cover.jpg or .png) is
 * decoded with stb_image, shrunk to the size the player shows it at, and
 * written as a small PNG (ur0:data/engram/cover_k<slot>.png), which Paf loads.
 *
 * The decode runs on a stack of its own, its memory is one kernel block got
 * for it and given back after, and the file names are fixed (but for the
 * slot's number): Engram passes no pointers in.
 */

#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/sysclib.h>
#include <psp2kern/kernel/threadmgr.h>
#include <psp2kern/io/fcntl.h>
#include <stdint.h>

#define COVER_JPG "ur0:data/engram/cover.jpg"
#define COVER_PNG "ur0:data/engram/cover.png"
#define COVER_OUT "ur0:data/engram/cover_k%d.png" /* the slot, 0 to 7 */

void kernel_log(const char *fmt, ...); /* main.c: a line in kernel_log.txt, while Logging is on */

#define FILE_MAX   (8 * 1024 * 1024)
#define PIXELS_MAX (2048 * 2048)
#define ARENA_MAX  (40 * 1024 * 1024)
#define STACK_SIZE (64 * 1024)

/* ---- One block of kernel memory for a decode, handed out in order ---- */

static uint8_t *arena;
static uint32_t arena_size, arena_used;

static void *arena_alloc(uint32_t size) {
	uint32_t at = (arena_used + 15) & ~15u;
	if (at + 16 + size > arena_size)
		return NULL;
	*(uint32_t *)(arena + at) = size;
	arena_used = at + 16 + size;
	return arena + at + 16;
}

static void *arena_realloc(void *p, uint32_t size) {
	if (!p)
		return arena_alloc(size);
	uint32_t old = *(uint32_t *)((uint8_t *)p - 16);
	if (size <= old)
		return p;
	void *q = arena_alloc(size);
	if (q)
		memcpy(q, p, old);
	return q;
}

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_ASSERT(x) ((void)0)
#define STBI_MALLOC(sz) arena_alloc((uint32_t)(sz))
#define STBI_REALLOC(p, sz) arena_realloc((p), (uint32_t)(sz))
#define STBI_FREE(p) ((void)(p))
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#include "../third_party/stb_image.h" /* shared with Engram */
#pragma GCC diagnostic pop

/* ---- A PNG with its pixels stored, not compressed ---- */

static uint32_t crc_table[256];

static void crc_init(void) {
	if (crc_table[1])
		return;
	for (uint32_t n = 0; n < 256; n++) {
		uint32_t c = n;
		for (int k = 0; k < 8; k++)
			c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
		crc_table[n] = c;
	}
}

static uint32_t crc_add(uint32_t crc, const uint8_t *p, uint32_t n) {
	while (n--)
		crc = crc_table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
	return crc;
}

static uint8_t *put32(uint8_t *p, uint32_t v) {
	p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
	return p + 4;
}

/* A chunk: length, type, data, CRC of type and data. */
static uint8_t *chunk(uint8_t *p, const char *type, const uint8_t *data, uint32_t n) {
	p = put32(p, n);
	memcpy(p, type, 4);
	if (n && data != p + 4)
		memmove(p + 4, data, n);
	uint32_t crc = crc_add(0xFFFFFFFFu, p, 4 + n) ^ 0xFFFFFFFFu;
	return put32(p + 4 + n, crc);
}

/* rgb: w*h*3. Returns the PNG's size, written at out (big enough: see below). */
static uint32_t make_png(uint8_t *out, const uint8_t *rgb, int w, int h) {
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	uint8_t *p = out;
	memcpy(p, sig, 8);
	p += 8;

	uint8_t ihdr[13];
	put32(ihdr, w);
	put32(ihdr + 4, h);
	ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
	p = chunk(p, "IHDR", ihdr, 13);

	/* IDAT's data, built in place after its 8-byte head: zlib, stored blocks. */
	uint8_t *z = p + 8, *d = z;
	*d++ = 0x78; *d++ = 0x01;
	uint32_t row = 1 + (uint32_t)w * 3, raw = row * (uint32_t)h, done = 0;
	uint32_t a = 1, b = 0; /* Adler-32 */
	int y = 0;
	uint32_t in_row = 0;
	while (done < raw) {
		uint32_t n = raw - done > 65535 ? 65535 : raw - done;
		*d++ = done + n == raw;
		*d++ = n; *d++ = n >> 8; *d++ = ~n; *d++ = (~n) >> 8;
		for (uint32_t i = 0; i < n; i++) {
			uint8_t v = in_row == 0 ? 0 : rgb[(uint32_t)y * w * 3 + in_row - 1];
			*d++ = v;
			a = (a + v) % 65521;
			b = (b + a) % 65521;
			if (++in_row == row) {
				in_row = 0;
				y++;
			}
		}
		done += n;
	}
	d = put32(d, (b << 16) | a);
	p = chunk(p, "IDAT", z, (uint32_t)(d - z));
	p = chunk(p, "IEND", NULL, 0);
	return (uint32_t)(p - out);
}

static uint32_t png_size_max(int w, int h) {
	uint32_t raw = (1 + (uint32_t)w * 3) * (uint32_t)h;
	return 8 + 25 + 12 + 2 + raw + (raw / 65535 + 1) * 5 + 4 + 12 + 64;
}

/* ---- Shrinking: each output pixel the mean of the pixels it covers ---- */

static void shrink(const uint8_t *src, int sw, int sh, uint8_t *dst, int dw, int dh) {
	for (int y = 0; y < dh; y++) {
		int y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
		if (y1 <= y0)
			y1 = y0 + 1;
		for (int x = 0; x < dw; x++) {
			int x0 = x * sw / dw, x1 = (x + 1) * sw / dw;
			if (x1 <= x0)
				x1 = x0 + 1;
			uint32_t r = 0, g = 0, bl = 0, n = 0;
			for (int yy = y0; yy < y1; yy++) {
				const uint8_t *s = src + ((uint32_t)yy * sw + x0) * 3;
				for (int xx = x0; xx < x1; xx++, s += 3) {
					r += s[0]; g += s[1]; bl += s[2]; n++;
				}
			}
			uint8_t *o = dst + ((uint32_t)y * dw + x) * 3;
			o[0] = r / n; o[1] = g / n; o[2] = bl / n;
		}
	}
}

/* ---- The job ---- */

/* A JPEG's or PNG's size, from its header. */
static int image_size(const uint8_t *d, uint32_t n, int *w, int *h) {
	if (n >= 24 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') {
		*w = (d[16] << 24) | (d[17] << 16) | (d[18] << 8) | d[19];
		*h = (d[20] << 24) | (d[21] << 16) | (d[22] << 8) | d[23];
		return 1;
	}
	if (n < 4 || d[0] != 0xFF || d[1] != 0xD8)
		return 0;
	uint32_t i = 2;
	while (i + 9 < n) {
		if (d[i] != 0xFF)
			return 0;
		uint8_t m = d[i + 1];
		if (m == 0xFF) {
			i++;
			continue;
		}
		uint32_t len = (d[i + 2] << 8) | d[i + 3];
		if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
			*h = (d[i + 5] << 8) | d[i + 6];
			*w = (d[i + 7] << 8) | d[i + 8];
			return 1;
		}
		i += 2 + len;
	}
	return 0;
}

typedef struct {
	int size;   /* the longer side wanted */
	int png;    /* the cover Engram copied out is cover.png, not cover.jpg */
	int slot;   /* the cover_k file to write */
	int result; /* (source w << 16) | h, or < 0 */
} Job;

#define ERR_NO_FILE    (-1)
#define ERR_TOO_BIG    (-2)
#define ERR_NOT_IMAGE  (-3)
#define ERR_NO_MEMORY  (-4)
#define ERR_DECODE     (-5)
#define ERR_WRITE      (-6)

static int run(void *arg) {
	Job *job = (Job *)arg;
	SceUID fd = ksceIoOpen(job->png ? COVER_PNG : COVER_JPG, SCE_O_RDONLY, 0);
	if (fd < 0)
		return job->result = ERR_NO_FILE;
	SceOff end = ksceIoLseek(fd, 0, SCE_SEEK_END);
	ksceIoLseek(fd, 0, SCE_SEEK_SET);
	if (end <= 0 || end > FILE_MAX) {
		ksceIoClose(fd);
		return job->result = ERR_TOO_BIG;
	}
	uint32_t file_size = (uint32_t)end;

	/* The header first, for the size of block the decode needs. */
	uint8_t head[4096];
	int got = ksceIoRead(fd, head, sizeof(head));
	int w = 0, h = 0;
	if (got <= 0 || !image_size(head, (uint32_t)got, &w, &h) || w <= 0 || h <= 0) {
		ksceIoClose(fd);
		return job->result = ERR_NOT_IMAGE;
	}
	if ((uint32_t)w * (uint32_t)h > PIXELS_MAX) {
		ksceIoClose(fd);
		return job->result = ERR_TOO_BIG;
	}
	int ow = job->size, oh = job->size;
	if (w > h)
		oh = (int)((uint32_t)job->size * h / w);
	else if (h > w)
		ow = (int)((uint32_t)job->size * w / h);
	if (ow < 1) ow = 1;
	if (oh < 1) oh = 1;

	/* file, decoded pixels, stb's planes while it works (as much again at
	 * most), the shrunk pixels, the PNG, and a little to spare. */
	uint32_t pixels = (uint32_t)w * h * 3;
	uint32_t need = file_size + pixels * (job->png ? 4 : 2) + (uint32_t)ow * oh * 3 + png_size_max(ow, oh) + 512 * 1024;
	need = (need + 0xFFF) & ~0xFFFu;
	if (need > ARENA_MAX) {
		ksceIoClose(fd);
		return job->result = ERR_TOO_BIG;
	}
	/* The game's memory first, free while no game's open: kernel memory had
	 * no 6 MB for a 600x600 cover, nor the user main memory any (0x80024302,
	 * 2026-12-02). Kernel memory if a game has it. Given back at the end. */
	static const struct { uint32_t type, round; const char *name; } kinds[] = {
		{ SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_ROOT_GAME_RW, 0xFFFFF, "game" },
		{ SCE_KERNEL_MEMBLOCK_TYPE_KERNEL_RW, 0xFFF, "kernel" },
	};
	SceUID block = -1;
	for (unsigned k = 0; k < sizeof(kinds) / sizeof(kinds[0]) && block < 0; k++) {
		uint32_t size = (need + kinds[k].round) & ~kinds[k].round;
		block = ksceKernelAllocMemBlock("EngramCover", kinds[k].type, size, NULL);
		kernel_log("cover: %u KB of %s memory for %dx%d: 0x%08X\n", (unsigned)(size / 1024), kinds[k].name, w, h,
		           block);
		if (block >= 0)
			need = size;
	}
	if (block < 0) {
		ksceIoClose(fd);
		return job->result = ERR_NO_MEMORY;
	}
	void *base = NULL;
	ksceKernelGetMemBlockBase(block, &base);
	arena = base;
	arena_size = need;
	arena_used = 0;

	int result = ERR_DECODE;
	uint8_t *file = arena_alloc(file_size);
	ksceIoLseek(fd, 0, SCE_SEEK_SET);
	got = file ? ksceIoRead(fd, file, file_size) : -1;
	ksceIoClose(fd);
	if (got == (int)file_size) {
		int dw = 0, dh = 0, comp = 0;
		uint8_t *rgb = stbi_load_from_memory(file, (int)file_size, &dw, &dh, &comp, 3);
		uint8_t *small = rgb ? arena_alloc((uint32_t)ow * oh * 3) : NULL;
		uint8_t *png = small ? arena_alloc(png_size_max(ow, oh)) : NULL;
		if (!rgb) {
			result = ERR_DECODE;
		} else if (!png) {
			result = ERR_NO_MEMORY;
		} else {
			shrink(rgb, dw, dh, small, ow, oh);
			crc_init();
			uint32_t n = make_png(png, small, ow, oh);
			char path[48];
			snprintf(path, sizeof(path), COVER_OUT, job->slot);
			SceUID out = ksceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
			int wrote = out >= 0 ? ksceIoWrite(out, png, n) : -1;
			if (out >= 0)
				ksceIoClose(out);
			result = wrote == (int)n ? (dw << 16) | dh : ERR_WRITE;
		}
		kernel_log("cover: decoded %dx%d (%u KB of %u used), PNG %dx%d: %d\n", dw, dh,
		           (unsigned)(arena_used / 1024), (unsigned)(arena_size / 1024), ow, oh, result);
	} else {
		result = ERR_NO_FILE;
	}
	arena = NULL;
	ksceKernelFreeMemBlock(block);
	return job->result = result;
}

static SceUID cover_lock = -1;

/* A syscall, for Engram: makes cover_k<slot>.png of the cover Engram copied
 * out (cover.png with ENGRAM_COVER_PNG in `request`, else cover.jpg), as many
 * pixels on its longer side as `request`'s low 16 bits, the slot in bits 20
 * to 22. Returns the source's (w << 16) | h, or < 0. One at a time. */
#define ENGRAM_COVER_PNG 0x10000
#define ENGRAM_COVER_SLOT_SHIFT 20
int engram_kernel_cover(int request) {
	int size = request & 0xFFFF;
	if (size < 16 || size > 512)
		return -100;
	if (cover_lock < 0)
		cover_lock = ksceKernelCreateMutex("EngramCover", 0, 0, NULL);
	if (cover_lock >= 0)
		ksceKernelLockMutex(cover_lock, 1, NULL);
	Job job = { size, (request & ENGRAM_COVER_PNG) != 0, (request >> ENGRAM_COVER_SLOT_SHIFT) & 7, -101 };
	int rc = ksceKernelRunWithStack(STACK_SIZE, run, &job);
	if (cover_lock >= 0)
		ksceKernelUnlockMutex(cover_lock, 1);
	return rc < 0 && job.result == -101 ? rc : job.result;
}
