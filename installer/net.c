#include "net.h"

#include <curl/curl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca_certs.h"
#include "sha256.h"

// The Vita's own HTTPS library (SceHttp on SceSsl) offers only ciphers GitHub
// stopped taking in late 2026, so its handshake failed (0x80435061). This is
// curl on mbedTLS instead, from VitaSDK, which speaks TLS 1.2 and 1.3 with the
// ciphers servers use today, and trusts only the authorities of ca_certs.h.
#define USER_AGENT "EngramInstaller"
#define NET_POOL (1024 * 1024)
#define CONNECT_TIMEOUT_S 20L
#define STALL_S 20L // a download that sends nothing for this long is given up
#define MAX_REDIRECTS 5L

static bool started;

// Every failure goes into a log in the installer's folder, so a quiet failure
// can be looked into.
#define LOG_DIR "ux0:data/engram_installer"
#define LOG_PATH LOG_DIR "/net_log.txt"
#define LOG_MAX (64 * 1024) // then it starts again
static char last_error[160];

static void net_log(const char *fmt, ...) {
	char line[400];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n >= (int)sizeof(line))
		n = (int)sizeof(line) - 1;
	sceIoMkdir(LOG_DIR, 0777);
	SceIoStat st;
	bool big = sceIoGetstat(LOG_PATH, &st) >= 0 && st.st_size > LOG_MAX;
	SceUID fd = sceIoOpen(LOG_PATH, SCE_O_WRONLY | SCE_O_CREAT | (big ? SCE_O_TRUNC : SCE_O_APPEND), 0666);
	if (fd < 0)
		return;
	sceIoWrite(fd, line, (SceSize)n);
	sceIoClose(fd);
}

static void failed(const char *url, const char *why) {
	snprintf(last_error, sizeof(last_error), "%s", why);
	net_log("failed: %s\n  %s\n", url, why);
}

const char *net_last_error(void) {
	return last_error;
}

static bool start_once(char *why, int why_size);

bool net_start(char *why, int why_size) {
	// One thread at a time: the background lookups and an install may both get here first.
	static volatile int busy;
	while (__sync_lock_test_and_set(&busy, 1))
		sceKernelDelayThread(10 * 1000);
	bool ok = start_once(why, why_size);
	__sync_lock_release(&busy);
	return ok;
}

static bool start_once(char *why, int why_size) {
	if (!started) {
		// (this answers with an error if something else loaded it first, which is fine)
		sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
		SceNetInitParam param;
		param.memory = malloc(NET_POOL);
		param.size = NET_POOL;
		param.flags = 0;
		if (!param.memory) {
			snprintf(why, (size_t)why_size, "Out of memory for the network.");
			return false;
		}
		sceNetInit(&param);
		sceNetCtlInit();
		CURLcode res = curl_global_init(CURL_GLOBAL_DEFAULT);
		if (res != CURLE_OK) {
			snprintf(why, (size_t)why_size, "Couldn't start the network (%s).", curl_easy_strerror(res));
			return false;
		}
		net_log("network started: %s, %d certificates\n", curl_version(), CA_CERT_COUNT);
		started = true;
	}
	int state = SCE_NETCTL_STATE_DISCONNECTED;
	if (sceNetCtlInetGetState(&state) < 0 || state != SCE_NETCTL_STATE_CONNECTED) {
		snprintf(why, (size_t)why_size, "The Vita isn't connected to the internet.");
		return false;
	}
	return true;
}

// "github.com" of "https://github.com/a/b", for messages.
static void host_of(const char *url, char *host, int size) {
	const char *from = strstr(url, "://");
	from = from ? from + 3 : url;
	int n = 0;
	while (from[n] && from[n] != '/' && n < size - 1) {
		host[n] = from[n];
		n++;
	}
	host[n] = '\0';
}

// What one transfer has, for its write callback.
typedef struct {
	CURL *curl;
	bool began;     // the first piece of the body has come: its status and size are known
	long status;    // not 200: nothing is kept
	long long said; // the size the server gave, or -1
	long long max;
	long long got;
	bool too_big, stopped, write_failed;
	// net_get: into memory
	char *buf;
	long long room;
	void (*progress_mem)(int got, int total);
	// net_get_file: into a file, hashed as it comes
	SceUID fd;
	Sha256 *sha;
	bool (*progress_file)(int got, int total);
	char *why;
	int why_size;
	const char *path;
} Transfer;

static bool begin(Transfer *t) {
	t->began = true;
	curl_easy_getinfo(t->curl, CURLINFO_RESPONSE_CODE, &t->status);
	curl_off_t cl = -1;
	if (curl_easy_getinfo(t->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl) != CURLE_OK)
		cl = -1;
	t->said = cl;
	if (t->status != 200)
		return false;
	if (t->said > t->max) {
		t->too_big = true;
		return false;
	}
	return true;
}

static size_t to_memory(char *data, size_t size, size_t n, void *user) {
	Transfer *t = (Transfer *)user;
	size_t len = size * n;
	if (!t->began && !begin(t))
		return 0;
	if (t->got + (long long)len > t->max) {
		t->too_big = true;
		return 0;
	}
	if (t->got + (long long)len > t->room) {
		long long room = t->room ? t->room : (t->said > 0 ? t->said : 64 * 1024);
		while (room < t->got + (long long)len)
			room *= 2;
		if (room > t->max)
			room = t->max;
		char *bigger = realloc(t->buf, (size_t)room + 1);
		if (!bigger)
			return 0;
		t->buf = bigger;
		t->room = room;
	}
	memcpy(t->buf + t->got, data, len);
	t->got += (long long)len;
	if (t->progress_mem)
		t->progress_mem((int)t->got, t->said > 0 ? (int)t->said : 0);
	return len;
}

static size_t to_file(char *data, size_t size, size_t n, void *user) {
	Transfer *t = (Transfer *)user;
	size_t len = size * n;
	if (!t->began && !begin(t))
		return 0;
	if (t->got + (long long)len > t->max) {
		t->too_big = true;
		return 0;
	}
	sha256_add(t->sha, (const uint8_t *)data, (uint32_t)len);
	for (size_t done_n = 0; done_n < len;) {
		int w = sceIoWrite(t->fd, data + done_n, (SceSize)(len - done_n));
		if (w <= 0) {
			snprintf(t->why, (size_t)t->why_size, "Couldn't write to %s (0x%08X). Is the memory card full?", t->path,
			         (unsigned)w);
			t->write_failed = true;
			return 0;
		}
		done_n += (size_t)w;
	}
	t->got += (long long)len;
	if (t->progress_file && !t->progress_file((int)t->got, t->said > 0 ? (int)t->said : 0)) {
		t->stopped = true;
		return 0;
	}
	return len;
}

// One GET with t's callback; true if a whole 200 came. Otherwise why says what
// went wrong.
static bool run(const char *url, const char *accept, Transfer *t, size_t (*write)(char *, size_t, size_t, void *),
                char *why, int why_size) {
	char host[64], err[CURL_ERROR_SIZE] = "";
	host_of(url, host, sizeof(host));
	CURL *curl = curl_easy_init();
	if (!curl) {
		snprintf(why, (size_t)why_size, "Couldn't set up the request to %s.", host);
		return false;
	}
	t->curl = curl;
	struct curl_blob ca = {(void *)ca_bundle, sizeof(ca_bundle) - 1, CURL_BLOB_NOCOPY};
	struct curl_slist *headers = NULL;
	if (accept) {
		char line[128];
		snprintf(line, sizeof(line), "Accept: %s", accept);
		headers = curl_slist_append(headers, line);
	}
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, USER_AGENT);
	if (headers)
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L); // a release's file is a redirect away
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, MAX_REDIRECTS);
	curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &ca);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
	curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NO_REVOKE);
	curl_easy_setopt(curl, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, CONNECT_TIMEOUT_S);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, STALL_S);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 64L * 1024);
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, err);
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, t);
	CURLcode res = curl_easy_perform(curl);
	long status = t->status;
	if (!t->began)
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	curl_slist_free_all(headers);
	curl_easy_cleanup(curl);
	t->curl = NULL;

	const char *detail = err[0] ? err : curl_easy_strerror(res);
	if (t->write_failed)
		return false; // why already says
	if (t->stopped) {
		snprintf(why, (size_t)why_size, "Stopped.");
		return false;
	}
	if (t->too_big) {
		snprintf(why, (size_t)why_size, "%s sent more than expected.", host);
		return false;
	}
	if (status != 0 && status != 200) {
		snprintf(why, (size_t)why_size, "%s answered %ld.", host, status);
		return false;
	}
	switch (res) {
	case CURLE_OK:
		break;
	case CURLE_PEER_FAILED_VERIFICATION:
		snprintf(why, (size_t)why_size, "Couldn't check that %s is who it says (%s). Is the Vita's date right?", host,
		         detail);
		return false;
	case CURLE_SSL_CONNECT_ERROR:
		snprintf(why, (size_t)why_size, "Couldn't talk securely with %s (%s).", host, detail);
		return false;
	case CURLE_COULDNT_RESOLVE_HOST:
	case CURLE_COULDNT_CONNECT:
	case CURLE_OPERATION_TIMEDOUT:
		snprintf(why, (size_t)why_size, "Couldn't reach %s (%s).", host, detail);
		return false;
	case CURLE_WRITE_ERROR:
		snprintf(why, (size_t)why_size, "Out of memory for the download.");
		return false;
	default:
		snprintf(why, (size_t)why_size, "The connection to %s broke (%s).", host, detail);
		return false;
	}
	if (t->said >= 0 && t->got != t->said) {
		snprintf(why, (size_t)why_size, "%s sent less than expected.", host);
		return false;
	}
	return true;
}

char *net_get(const char *url, const char *accept, int max, int *len, void (*progress)(int got, int total), char *why,
              int why_size) {
	Transfer t;
	memset(&t, 0, sizeof(t));
	t.max = max;
	t.said = -1;
	t.progress_mem = progress;
	t.why = why;
	t.why_size = why_size;
	if (!run(url, accept, &t, to_memory, why, why_size)) {
		free(t.buf);
		failed(url, why);
		return NULL;
	}
	if (!t.buf) { // an empty answer
		t.buf = malloc(1);
		if (!t.buf) {
			snprintf(why, (size_t)why_size, "Out of memory for the download.");
			failed(url, why);
			return NULL;
		}
	}
	t.buf[t.got] = '\0';
	*len = (int)t.got;
	return t.buf;
}

bool net_get_file(const char *url, const char *path, unsigned max, int *len, char digest[65],
                  bool (*progress)(int got, int total), char *why, int why_size) {
	SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	if (fd < 0) {
		snprintf(why, (size_t)why_size, "Couldn't make %s (0x%08X).", path, (unsigned)fd);
		failed(url, why);
		return false;
	}
	Sha256 sha;
	sha256_begin(&sha);
	Transfer t;
	memset(&t, 0, sizeof(t));
	t.max = max;
	t.said = -1;
	t.fd = fd;
	t.sha = &sha;
	t.progress_file = progress;
	t.why = why;
	t.why_size = why_size;
	t.path = path;
	bool ok = run(url, NULL, &t, to_file, why, why_size);
	sceIoClose(fd);
	if (!ok) {
		sceIoRemove(path);
		failed(url, why);
		return false;
	}
	sha256_end(&sha, digest);
	*len = (int)t.got;
	return true;
}
