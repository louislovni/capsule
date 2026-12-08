/* lr_3ds_save.h: a 3DS game's save folder <-> its one .sav file (see the header). The file: "C3DSAVE1", the title
 * (u64 LE), then each file of the folder: its path in it (u32 LE length, UTF-8, '/'), its size (u32 LE), its bytes. */
#include "lr_3ds_save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#else
#include <dirent.h>
#include <unistd.h>
#endif

#define MAGIC "C3DSAVE1"
#define MAX_PACK (32u << 20)
#define MAX_FILES 256

/* ---- files, by UTF-8 path on every system ---- */

#ifdef _WIN32
static wchar_t* wide(const char* s) {
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t* w = n > 0 ? malloc((size_t) n * sizeof(wchar_t)) : NULL;
	if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
	return w;
}
static FILE* open_file(const char* path, const char* mode) {
	wchar_t *w = wide(path), *m = wide(mode);
	FILE* f = w && m ? _wfopen(w, m) : NULL;
	free(w), free(m);
	return f;
}
static bool stat_file(const char* path, long long* mtime, long long* size, bool* dir) {
	wchar_t* w = wide(path);
	struct _stat64 st;
	const bool ok = w && _wstat64(w, &st) == 0;
	free(w);
	if (!ok) return false;
	if (mtime) *mtime = st.st_mtime;
	if (size) *size = st.st_size;
	if (dir) *dir = (st.st_mode & _S_IFDIR) != 0;
	return true;
}
static void make_dir(const char* path) {
	wchar_t* w = wide(path);
	if (w) CreateDirectoryW(w, NULL);
	free(w);
}
static void remove_file(const char* path) {
	wchar_t* w = wide(path);
	if (w) DeleteFileW(w);
	free(w);
}
/* The names in a folder (not . or ..), each malloc'd; how many. */
static int list_dir(const char* path, char** names, int max) {
	char pattern[4096];
	snprintf(pattern, sizeof pattern, "%s\\*", path);
	wchar_t* w = wide(pattern);
	if (!w) return 0;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(w, &fd);
	free(w);
	if (h == INVALID_HANDLE_VALUE) return 0;
	int n = 0;
	do {
		if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
		int len = WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, NULL, 0, NULL, NULL);
		char* name = len > 0 ? malloc((size_t) len) : NULL;
		if (!name) continue;
		WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, len, NULL, NULL);
		if (n < max) names[n++] = name;
		else free(name);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return n;
}
#else
static FILE* open_file(const char* path, const char* mode) { return fopen(path, mode); }
static bool stat_file(const char* path, long long* mtime, long long* size, bool* dir) {
	struct stat st;
	if (stat(path, &st) != 0) return false;
	if (mtime) *mtime = (long long) st.st_mtime;
	if (size) *size = (long long) st.st_size;
	if (dir) *dir = S_ISDIR(st.st_mode);
	return true;
}
static void make_dir(const char* path) { mkdir(path, 0755); }
static void remove_file(const char* path) { unlink(path); }
static int list_dir(const char* path, char** names, int max) {
	DIR* d = opendir(path);
	if (!d) return 0;
	int n = 0;
	struct dirent* e;
	while ((e = readdir(d)) && n < max) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		names[n] = strdup(e->d_name);
		if (names[n]) n++;
	}
	closedir(d);
	return n;
}
#endif

/* Every folder on the way to path's last part */
static void make_dirs(const char* path) {
	char buf[8300];
	snprintf(buf, sizeof buf, "%s", path);
	for (char* p = buf + 1; *p; p++) {
		if (*p == '/' || *p == '\\') {
			const char c = *p;
			*p = 0;
			make_dir(buf);
			*p = c;
		}
	}
}

static uint8_t* read_all(const char* path, size_t* size, size_t max) {
	*size = 0;
	FILE* f = open_file(path, "rb");
	if (!f) return NULL;
	uint8_t* data = NULL;
	if (fseek(f, 0, SEEK_END) == 0) {
		long n = ftell(f);
		if (n >= 0 && (size_t) n <= max && fseek(f, 0, SEEK_SET) == 0) {
			data = malloc(n ? (size_t) n : 1);
			if (data && fread(data, 1, (size_t) n, f) == (size_t) n) *size = (size_t) n;
			else free(data), data = NULL;
		}
	}
	fclose(f);
	return data;
}

static bool write_all(const char* path, const uint8_t* data, size_t size) {
	char tmp[8400];
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	FILE* f = open_file(tmp, "wb");
	if (!f) return false;
	const bool ok = fwrite(data, 1, size, f) == size;
	if (fclose(f) != 0 || !ok) {
		remove_file(tmp);
		return false;
	}
#ifdef _WIN32
	wchar_t *wt = wide(tmp), *wp = wide(path);
	const bool moved = wt && wp && MoveFileExW(wt, wp, MOVEFILE_REPLACE_EXISTING);
	free(wt), free(wp);
#else
	const bool moved = rename(tmp, path) == 0;
#endif
	if (!moved) remove_file(tmp);
	return moved;
}

/* ---- the title's folder ---- */

bool lr3ds_title(const char* romPath, uint64_t* title) {
	FILE* f = romPath ? open_file(romPath, "rb") : NULL;
	if (!f) return false;
	uint8_t head[0x200];
	bool ok = false;
	if (fread(head, 1, sizeof head, f) == sizeof head) {
		long ncch = -1;
		if (!memcmp(head + 0x100, "NCSD", 4)) {
			/* a cart image: its first partition (the game's NCCH), offset in 0x200-byte units */
			const uint32_t units = head[0x120] | head[0x121] << 8 | head[0x122] << 16 | (uint32_t) head[0x123] << 24;
			ncch = (long) units * 0x200;
		} else if (!memcmp(head + 0x100, "NCCH", 4)) {
			ncch = 0;
		}
		uint8_t n[0x200];
		if (ncch >= 0 && fseek(f, ncch, SEEK_SET) == 0 && fread(n, 1, sizeof n, f) == sizeof n && !memcmp(n + 0x100, "NCCH", 4)) {
			uint64_t id = 0;
			for (int i = 7; i >= 0; i--) id = id << 8 | n[0x118 + i];
			*title = id;
			ok = id != 0;
		}
	}
	fclose(f);
	return ok;
}

static void data_dir(const char* userDir, uint64_t title, char* out, size_t cap) {
	snprintf(out, cap, "%s/sdmc/Nintendo 3DS/00000000000000000000000000000000/00000000000000000000000000000000/title/%08x/%08x/data",
	         userDir, (unsigned) (title >> 32), (unsigned) (title & 0xFFFFFFFFu));
}

/* The folder's files (paths under it), newest change and a fingerprint of their dates and sizes */
typedef struct {
	char* paths[MAX_FILES];
	int count;
	long long newest;
	unsigned long long print;
} Listing;

static void walk(const char* root, const char* rel, Listing* l) {
	char dir[4096];
	if (*rel) snprintf(dir, sizeof dir, "%s/%s", root, rel);
	else snprintf(dir, sizeof dir, "%s", root);
	char* names[MAX_FILES];
	const int n = list_dir(dir, names, MAX_FILES);
	for (int i = 0; i < n; i++) {
		char sub[4096], full[8300];
		if (*rel) snprintf(sub, sizeof sub, "%s/%s", rel, names[i]);
		else snprintf(sub, sizeof sub, "%s", names[i]);
		snprintf(full, sizeof full, "%s/%s", root, sub);
		long long mtime = 0, size = 0;
		bool isDir = false;
		if (stat_file(full, &mtime, &size, &isDir)) {
			if (isDir) {
				walk(root, sub, l);
			} else if (l->count < MAX_FILES && !strstr(names[i], ".tmp")) {
				l->paths[l->count++] = strdup(sub);
				if (mtime > l->newest) l->newest = mtime;
				l->print = l->print * 1000003u + (unsigned long long) mtime * 31u + (unsigned long long) size;
				for (const char* c = sub; *c; c++) l->print = l->print * 131u + (unsigned char) *c;
			}
		}
		free(names[i]);
	}
}

static void free_listing(Listing* l) {
	for (int i = 0; i < l->count; i++) free(l->paths[i]);
	l->count = 0;
}

static void put32(uint8_t* p, uint32_t v) { p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24; }
static uint32_t get32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24; }

/* The folder as a pack (malloc'd), NULL when it has no files */
static uint8_t* pack(const char* root, uint64_t title, const Listing* l, size_t* size) {
	*size = 0;
	if (l->count == 0) return NULL;
	size_t cap = 1 << 20, at = 0;
	uint8_t* out = malloc(cap);
	if (!out) return NULL;
	memcpy(out, MAGIC, 8);
	for (int i = 0; i < 8; i++) out[8 + i] = (uint8_t) (title >> (8 * i));
	at = 16;
	for (int i = 0; i < l->count; i++) {
		char full[8300];
		snprintf(full, sizeof full, "%s/%s", root, l->paths[i]);
		size_t n = 0;
		uint8_t* data = read_all(full, &n, MAX_PACK);
		if (!data) continue;
		const size_t len = strlen(l->paths[i]);
		const size_t need = at + 8 + len + n;
		if (need > MAX_PACK) { free(data); free(out); return NULL; }
		if (need > cap) {
			while (cap < need) cap *= 2;
			uint8_t* grown = realloc(out, cap);
			if (!grown) { free(data); free(out); return NULL; }
			out = grown;
		}
		put32(out + at, (uint32_t) len), at += 4;
		memcpy(out + at, l->paths[i], len), at += len;
		put32(out + at, (uint32_t) n), at += 4;
		memcpy(out + at, data, n), at += n;
		free(data);
	}
	*size = at;
	return out;
}

/* A pack's files into the folder (the folder's other files gone) */
static bool unpack(const char* root, const uint8_t* p, size_t size, const Listing* old) {
	size_t at = 16;
	/* checked whole first: a torn file changes nothing */
	while (at < size) {
		if (at + 4 > size) return false;
		const uint32_t len = get32(p + at);
		if (len == 0 || len > 1024 || at + 4 + len + 4 > size) return false;
		const uint32_t n = get32(p + at + 4 + len);
		if (at + 8 + len + n > size) return false;
		at += 8 + len + n;
	}
	for (int i = 0; i < old->count; i++) {
		char full[8300];
		snprintf(full, sizeof full, "%s/%s", root, old->paths[i]);
		remove_file(full);
	}
	at = 16;
	bool ok = true;
	while (at < size) {
		const uint32_t len = get32(p + at);
		char rel[1100];
		memcpy(rel, p + at + 4, len);
		rel[len] = 0;
		const uint32_t n = get32(p + at + 4 + len);
		const uint8_t* data = p + at + 8 + len;
		at += 8 + len + n;
		if (strstr(rel, "..") || rel[0] == '/' || rel[0] == '\\') continue; /* only under the folder */
		char full[8300];
		snprintf(full, sizeof full, "%s/%s", root, rel);
		make_dirs(full);
		ok = write_all(full, data, n) && ok;
	}
	return ok;
}

static bool valid(const uint8_t* p, size_t size, uint64_t title) {
	if (size < 16 || memcmp(p, MAGIC, 8)) return false;
	uint64_t t = 0;
	for (int i = 7; i >= 0; i--) t = t << 8 | p[8 + i];
	return t == title;
}

static unsigned long long lastPrint;
static uint64_t lastTitle;

/* A mark beside the save folder once it has been packed: from then on a .sav gone (deleted on purpose, here or on
   another device) means the game starts over, not that the folder is to be packed again */
static void mark_path(const char* root, char* out, size_t cap) { snprintf(out, cap, "%s/../capsule-packed", root); }

static void set_mark(const char* root) {
	char mark[4200];
	mark_path(root, mark, sizeof mark);
	FILE* f = open_file(mark, "wb");
	if (f) fclose(f);
}

void lr3ds_restore(const char* userDir, uint64_t title, const char* savePath) {
	if (!userDir || !savePath || !title) return;
	char root[4096];
	data_dir(userDir, title, root, sizeof root);
	Listing l = {0};
	walk(root, "", &l);
	char mark[4200];
	mark_path(root, mark, sizeof mark);
	const bool packedBefore = stat_file(mark, NULL, NULL, NULL);
	size_t size = 0;
	uint8_t* saved = read_all(savePath, &size, MAX_PACK);
	long long savedTime = 0;
	stat_file(savePath, &savedTime, NULL, NULL);
	if (saved && valid(saved, size, title)) {
		size_t localSize = 0;
		uint8_t* local = pack(root, title, &l, &localSize);
		const bool same = local && localSize == size && !memcmp(local, saved, size);
		if (!same) {
			if (l.count == 0 || savedTime >= l.newest) {
				/* the .sav is newer (a save from the cloud, another device): into the folder */
				make_dirs(root);
				make_dir(root);
				unpack(root, saved, size, &l);
			} else if (local) {
				/* the folder is newer (played here since the last pack): it's the save */
				write_all(savePath, local, localSize);
			}
		}
		free(local);
	} else if (!saved && l.count > 0 && packedBefore) {
		/* the save was deleted (Capsule's "Supprimer la sauvegarde"): the game's folder emptied, it starts over */
		for (int i = 0; i < l.count; i++) {
			char full[8300];
			snprintf(full, sizeof full, "%s/%s", root, l.paths[i]);
			remove_file(full);
		}
	} else if (!saved && l.count > 0) {
		/* (the first time: a game played before saves were packed) */
		size_t localSize = 0;
		uint8_t* local = pack(root, title, &l, &localSize);
		if (local) write_all(savePath, local, localSize);
		free(local);
	}
	if (saved || l.count > 0) set_mark(root);
	free(saved);
	free_listing(&l);
	Listing now = {0};
	walk(root, "", &now);
	lastPrint = now.print;
	lastTitle = title;
	free_listing(&now);
}

bool lr3ds_flush(const char* userDir, uint64_t title, const char* savePath) {
	if (!userDir || !savePath || !title) return true;
	char root[4096];
	data_dir(userDir, title, root, sizeof root);
	Listing l = {0};
	walk(root, "", &l);
	bool ok = true;
	if (l.count > 0 && (l.print != lastPrint || title != lastTitle)) {
		size_t size = 0;
		uint8_t* local = pack(root, title, &l, &size);
		if (local) {
			size_t oldSize = 0;
			uint8_t* old = read_all(savePath, &oldSize, MAX_PACK);
			if (!old || oldSize != size || memcmp(old, local, size)) ok = write_all(savePath, local, size);
			free(old);
			free(local);
		}
		if (ok) lastPrint = l.print, lastTitle = title;
	}
	free_listing(&l);
	return ok;
}
