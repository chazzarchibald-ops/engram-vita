// Runs gcatalog.c's reading of Google Fonts' list on the ARM simulator:
//   arm-vita-eabi-gcc -O2 -Wall -marm -march=armv5te -mfloat-abi=soft -ffreestanding -nostdlib -nostartfiles
//     -I.. -I. -Wl,-Ttext=0x8000 -Wl,--build-id=none -o catalog.elf catalog_harness.c
//   arm-vita-eabi-run --memory-size 96m catalog.elf <list.json> | python check_catalog.py <list.json>
// It reads the list given (fonts.google.com/metadata/fonts), prints each
// family as it would be kept, saves the list and reads it back as the app
// does on its next start, and prints that too, with each one's file name.
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>

static int sys(int op, void *arg) {
	register int r0 __asm__("r0") = op;
	register void *r1 __asm__("r1") = arg;
	__asm__ volatile("svc 0x123456" : "+r"(r0) : "r"(r1) : "memory");
	return r0;
}

// ---- just enough C library ----
static uint8_t heap[64 * 1024 * 1024];
static size_t heap_at;
void *malloc(size_t n) { n = (n + 15) & ~(size_t)15; if (heap_at + n + 16 > sizeof(heap)) return 0; size_t *p = (size_t *)(heap + heap_at); *p = n; heap_at += n + 16; return (uint8_t *)p + 16; }
void free(void *p) { (void)p; }
void *memcpy(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; if (a < b) while (n--) *a++ = *b++; else while (n--) a[n] = b[n]; return d; }
void *memset(void *d, int c, size_t n) { uint8_t *a = d; while (n--) *a++ = (uint8_t)c; return d; }
int memcmp(const void *x, const void *y, size_t n) { const uint8_t *a = x, *b = y; for (; n--; a++, b++) if (*a != *b) return *a - *b; return 0; }
void *realloc(void *p, size_t n) { void *q = malloc(n); if (q && p) { size_t old = *(size_t *)((uint8_t *)p - 16); memcpy(q, p, old < n ? old : n); } return q; }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b; } return 0; }
char *strchr(const char *s, int c) { for (; *s; s++) if (*s == (char)c) return (char *)s; return c ? 0 : (char *)s; }
char *strstr(const char *h, const char *n) { size_t k = strlen(n); for (; *h; h++) if (!strncmp(h, n, k)) return (char *)h; return 0; }
unsigned long strtoul(const char *s, char **end, int base) { unsigned long v = 0; (void)base; while (*s >= '0' && *s <= '9') v = v * 10 + (unsigned long)(*s++ - '0'); if (end) *end = (char *)s; return v; }
int vsnprintf(char *out, size_t size, const char *f, va_list ap) {
	size_t n = 0;
#define PUT(c) do { if (n + 1 < size) out[n] = (c); n++; } while (0)
	for (; *f; f++) {
		if (*f != '%') { PUT(*f); continue; }
		f++;
		char pad = ' '; int width = 0;
		if (*f == '0') { pad = '0'; f++; }
		while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
		char buf[24]; int len = 0; const char *s = buf;
		if (*f == 's') { s = va_arg(ap, const char *); len = (int)strlen(s); }
		else if (*f == 'c') { buf[0] = (char)va_arg(ap, int); len = 1; }
		else if (*f == 'd' || *f == 'u') {
			long long v = *f == 'd' ? (long long)va_arg(ap, int) : (long long)va_arg(ap, unsigned);
			bool neg = v < 0; unsigned long long u = neg ? (unsigned long long)-v : (unsigned long long)v;
			char tmp[24]; int t = 0; do { tmp[t++] = (char)('0' + u % 10); u /= 10; } while (u);
			if (neg) buf[len++] = '-';
			while (t) buf[len++] = tmp[--t];
		} else if (*f == '%') { buf[0] = '%'; len = 1; }
		for (int i = len; i < width; i++) PUT(pad);
		for (int i = 0; i < len; i++) PUT(s[i]);
	}
	if (size) out[n < size ? n : size - 1] = '\0';
	return (int)n;
#undef PUT
}
int snprintf(char *out, size_t size, const char *f, ...) { va_list ap; va_start(ap, f); int n = vsnprintf(out, size, f, ap); va_end(ap); return n; }

// ---- the system, and the app's other files ----
static char *kept; static int kept_len;
int sceKernelLockMutex(SceUID a, int b, unsigned int *c) { (void)a; (void)b; (void)c; return 0; }
int sceKernelUnlockMutex(SceUID a, int b) { (void)a; (void)b; return 0; }
SceUID sceKernelCreateMutex(const char *a, SceUInt b, int c, SceKernelMutexOptParam *d) { (void)a; (void)b; (void)c; (void)d; return 1; }
SceUID sceKernelCreateSema(const char *a, SceUInt b, int c, int d, SceKernelSemaOptParam *e) { (void)a; (void)b; (void)c; (void)d; (void)e; return 1; }
int sceKernelWaitSema(SceUID a, int b, SceUInt *c) { (void)a; (void)b; (void)c; return 0; }
int sceKernelSignalSema(SceUID a, int b) { (void)a; (void)b; return 0; }
SceUID sceKernelCreateThread(const char *a, SceKernelThreadEntry b, int c, SceSize d, SceUInt e, int f, const SceKernelThreadOptParam *g) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; return -1; }
int sceKernelStartThread(SceUID a, SceSize b, void *c) { (void)a; (void)b; (void)c; return -1; }
int sceIoMkdir(const char *a, SceMode b) { (void)a; (void)b; return 0; }
bool file_write_checked(const char *path, const char *buf, int len) { (void)path; kept = malloc((size_t)len + 1); memcpy(kept, buf, (size_t)len); kept[len] = 0; kept_len = len; return true; }
char *file_read(const char *path, int max, int *len) { (void)path; if (!kept || kept_len > max) return 0; char *c = malloc((size_t)kept_len + 1); memcpy(c, kept, (size_t)kept_len + 1); *len = kept_len; return c; }
bool net_start(char *why, int size) { (void)why; (void)size; return false; }
char *net_get(const char *u, const char *a, int m, int *l, void (*p)(int, int), char *w, int s) { (void)u; (void)a; (void)m; (void)l; (void)p; (void)w; (void)s; return 0; }

#include "../gcatalog.c"

static void out(const char *s) { sys(4, (void *)s); }

static void print_list(const char *tag, const CatFont *list, int count) {
	static char line[512];
	for (int i = 0; i < count; i++) {
		const CatFont *f = &list[i];
		char file[64];
		catalog_file_name(f, file, sizeof(file));
		snprintf(line, sizeof(line), "%s\t%s\t%s\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%s\n", tag, f->family, f->designer,
		         f->kind, f->styles, f->weight, f->italic ? 1u : 0u, f->popularity, f->trending, (unsigned)f->added,
		         (unsigned)f->size, (unsigned)f->langs, file);
		out(line);
	}
}

void _start(void) {
	// the list's path, from the command line
	static char cmd[512];
	uint32_t args[2] = {(uint32_t)cmd, sizeof(cmd)};
	sys(0x15, args); // SYS_GET_CMDLINE
	char *path = cmd;
	while (*path && *path != ' ') path++;
	while (*path == ' ') path++;
	for (int n = (int)strlen(path); n && path[n - 1] == ' ';)
		path[--n] = '\0';
	heap_at = 0;
	uint32_t open_args[3] = {(uint32_t)path, 1, strlen(path)}; // "rb"
	int fh = sys(0x01, open_args);
	uint32_t flen_args[1] = {(uint32_t)fh};
	int size = fh >= 0 ? sys(0x0C, flen_args) : -1;
	char *json = size > 0 ? malloc((size_t)size + 1) : 0;
	if (!json) {
		static char why[600];
		snprintf(why, sizeof(why), "couldn't read the list: cmd [%s] path [%s] handle %d size %d\n", cmd, path, fh, size);
		out(why);
		sys(0x18, (void *)0x20026);
	}
	uint32_t read_args[3] = {(uint32_t)fh, (uint32_t)json, (uint32_t)size};
	int left = sys(0x06, read_args);
	json[size - left] = 0;
	CatFont *list = 0;
	int count = parse_list(json, size - left, &list);
	static char line[64];
	snprintf(line, sizeof(line), "count\t%d\n", count);
	out(line);
	if (count > 0) {
		print_list("json", list, count);
		save_list(list, count);
		CatFont *again = 0;
		int n = load_list(&again);
		snprintf(line, sizeof(line), "kept\t%d\t%d\n", n, kept_len);
		out(line);
		print_list("tsv", again, n);
	}
	sys(0x18, (void *)0x20026); // done
}
