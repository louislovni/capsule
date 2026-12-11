/* lr_bridge: host for the PokeDaisy libretro core. See lr_bridge.h. GPL v3. */
#include "lr_bridge.h"
#include "lr_gl.h"
#include "lr_vk.h"
#include "lr_3ds_save.h"
#include "lr_3ds_assist.h"
#include "lr_3ds_screen.h"

#include "libretro.h"

#include <dlfcn.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define RING_FRAMES 16384 /* power of two */
#define RING_MASK (RING_FRAMES - 1)
#define MAX_WIDTH 2048
#define MAX_HEIGHT 2048

struct LRCore {
	uint8_t* rom;
	size_t romSize;
	char* savePath;
	char* dataDir;
	uint64_t title3ds; /* a 3DS game (Azahar): its title, its save folder packed into savePath (lr_3ds_save.c) */
	char* user3ds;
	char* panel;
	bool variablesChanged; /* the panel changed: the core reads its options again */
	uint8_t* lastSave; /* what the battery save file holds */
	size_t lastSaveSize;

	enum retro_pixel_format format;
	uint8_t* rgba;
	unsigned width, height;
	unsigned audioRate;
	double fps;
	bool discardAudio;
	unsigned pictures3ds; /* the 3DS core's pictures handed (read back) */
	bool hideVideo; /* a fast-forward frame nobody will see: the core may skip its drawing */

	atomic_uint keys;
	atomic_int pointerX, pointerY;
	atomic_int analog[4]; /* the sticks: left x, y, right x, y (-32767..32767, y down) */
	atomic_bool pointerDown;
	/* A tap shorter than a frame (down and up between two polls) still shows as
	 * pressed for one frame, where it went down. */
	atomic_bool pointerLatch;
	atomic_bool pointerPolled; /* the core read the touch during this frame */

	int16_t ring[RING_FRAMES * 2];
	atomic_size_t ringWrite;
	atomic_size_t ringRead;
	atomic_bool ringFlush;

	/* A core drawing with the GPU (the 3DS's): lr_gl's context, its callbacks, and whether a frame is to read back. */
	bool hw;
	bool vk; /* drawn with Vulkan (lr_vk.c): the 3DS core on iOS */
	bool azahar; /* the 3DS core: one screen at a time, a battle's panel (lr_3ds_screen.c) */
	int userZoom;      /* the apps' ZOOM (lr_zoom) */
	bool stickZoomOut; /* the right stick clicked (R3): EXPAND zoomed out more, until clicked again */
	uint32_t lastKeys;
	struct retro_hw_render_callback hwRender;
};

/* The core's entry points, looked up by name: each core is its own dynamic
 * library (the two share hundreds of internal names, so they can't be linked
 * into one binary). */
typedef struct {
	void (*set_environment)(retro_environment_t);
	void (*set_video_refresh)(retro_video_refresh_t);
	void (*set_audio_sample)(retro_audio_sample_t);
	void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
	void (*set_input_poll)(retro_input_poll_t);
	void (*set_input_state)(retro_input_state_t);
	void (*init)(void);
	void (*deinit)(void);
	bool (*load_game)(const struct retro_game_info*);
	void (*unload_game)(void);
	void (*run)(void);
	void (*reset)(void);
	void (*get_system_info)(struct retro_system_info*);
	void (*get_system_av_info)(struct retro_system_av_info*);
	void (*set_controller_port_device)(unsigned, unsigned);
	void* (*get_memory_data)(unsigned);
	size_t (*get_memory_size)(unsigned);
	size_t (*serialize_size)(void);
	bool (*serialize)(void*, size_t);
	bool (*unserialize)(const void*, size_t);
	/* Co-op presence (PokeDaisy's GBA core only; NULL elsewhere): see lr_coop_frame. */
	int (*pd_coop_available)(void);
	int (*pd_coop_frame)(uint32_t, uint8_t*);
	void (*pd_coop_receive)(const uint8_t*, size_t, uint32_t);
	void (*pd_coop_stop)(void);
	/* A group (up to 3 partners): NULL with an older core (then slot 0 only, focus 0). */
	void (*pd_coop_receive_slot)(int, const uint8_t*, size_t, uint32_t);
	int (*pd_coop_focus)(void);
	/* ÉVÉNEMENTS (pd_events.inc): NULL with an older core */
	int (*pd_events)(char*, int);
	int (*pd_event_give)(int);
	/* Co-op joined battles (optional: an older core has none). */
	void (*pd_coop_battle_in)(int, const uint8_t*, size_t);
	int (*pd_coop_battle_out)(int*, uint8_t*, int);
	void (*pd_coop_battle_link)(int);
	/* The companion docked in the frontend's panel (PokeDaisy's GBA core only; NULL elsewhere): see lr_dock. */
	void (*pd_dock)(int, int);
	void (*pd_dock_open)(int);
	int (*pd_dock_is_open)(void);
	const uint32_t* (*pd_dock_pixels)(int*, int*, unsigned*);
	void (*pd_dock_touch)(int, int, int);
	void (*pd_language)(const char*); /* PokeDaisy's companion language, NULL elsewhere */
	int (*pd_scene)(int*, int);       /* the weather / light the frontend's effects follow, NULL elsewhere */
	int (*pd_lights)(float*, int);    /* the night's lights (doors, windows) on the field, NULL elsewhere */
	void (*pd_battle_sprites)(const char*); /* BATTLE SPRITES' DS cart, NULL elsewhere */
	int (*pd_assist)(char*, int);            /* Capsule's companion: the game's data as JSON (GBA and DS cores) */
	int (*pd_assist_map)(uint32_t*, int, int*, int*); /* its map: the region map with the player, as pixels */
	int (*pd_assist_zone)(int, int, char*, int); /* a place on that map: its wild monster and items */
	void (*pd_companion_off)(int);           /* PokeDaisy's companion off: the app's assistant asked for instead */
	int (*pd_assist_request)(int*, int*);
	void (*pd_hud_hidden)(int);              /* the core's HUD off: the app draws its own */
	void (*pd_ds_layout)(int);               /* a DS game's screens: one, or the touch screen small */
	void (*pd_zoom)(int);                    /* EXPAND's picture whole scales bigger or smaller */
	void (*pd_look)(int, int);               /* LOOK AROUND: EXPAND's window moved by the right stick */
	void (*pd_difficulty)(int);              /* DIFFICULTÉ: the trainers' teams stronger (0, 1, 2) */
	int (*pd_action)(int);                   /* the app's HUD buttons (1: the game's PC) */
	void (*pd_weather_cart)(const char*);   /* MÉTÉO DS's HeartGold / SoulSilver cart, NULL elsewhere */
	void (*pd_ambience)(int, int);          /* MÉTÉO DS / SAISONS on or off, NULL elsewhere */
	void (*pd_follower)(const char*);       /* POKÉMON QUI SUIT's HeartGold / SoulSilver cart, NULL elsewhere */
	void (*pd_dynamic_weather)(int);        /* MÉTÉO DYNAMIQUE */
	void (*pd_nature)(int);                 /* NATURE VIVANTE */
	bool (*pd_ff_sound)(bool);              /* SON EN ACCÉLÉRÉ: FF running; whether the game can have it */
	void (*pd_ff_sprites)(bool);            /* SPRITES EN ACCÉLÉRÉ: the animated pictures by the clock */
	int (*pd_ff_audio)(int16_t*, int);      /* ... one frame of real time's music and sounds */
} RetroAPI;

static RetroAPI api;

static char sError[512];

static void set_error(const char* format, ...) {
	va_list args;
	va_start(args, format);
	vsnprintf(sError, sizeof(sError), format, args);
	va_end(args);
	fprintf(stderr, "lr_bridge: %s\n", sError);
}

const char* lr_last_error(void) {
	return sError;
}

/* Libraries stay loaded once opened: a core is not written to be unloaded. */
#define MAX_LIBRARIES 4
static struct {
	char* path;
	void* handle;
} sLibraries[MAX_LIBRARIES];

/* Files by their UTF-8 paths (what every frontend passes). On Windows the C library takes the ANSI code page (a save
 * named "Pokémon ..." went elsewhere) and rename() never replaces an existing file: a save once there was never
 * written again (the game's new save lost on the PC). Wide paths and MoveFileExW's replace there. */
#ifdef _WIN32
static wchar_t* wide_path(const char* path) {
	int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
	if (n <= 0) {
		return NULL;
	}
	wchar_t* w = malloc(sizeof(wchar_t) * (size_t) n);
	if (w && MultiByteToWideChar(CP_UTF8, 0, path, -1, w, n) <= 0) {
		free(w);
		w = NULL;
	}
	return w;
}
#endif

static FILE* u8_fopen(const char* path, const char* mode) {
#ifdef _WIN32
	wchar_t* w = wide_path(path);
	wchar_t m[8];
	size_t i = 0;
	for (; mode[i] && i < 7; ++i) {
		m[i] = (wchar_t) mode[i];
	}
	m[i] = 0;
	FILE* f = w ? _wfopen(w, m) : NULL;
	free(w);
	return f ? f : fopen(path, mode);
#else
	return fopen(path, mode);
#endif
}

/* [from] in place of [to], replacing it. */
static bool u8_replace(const char* from, const char* to) {
#ifdef _WIN32
	wchar_t* a = wide_path(from);
	wchar_t* b = wide_path(to);
	bool ok = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	free(a);
	free(b);
	return ok;
#else
	return rename(from, to) == 0;
#endif
}

static void u8_remove(const char* path) {
#ifdef _WIN32
	wchar_t* w = wide_path(path);
	if (w) {
		_wremove(w);
	}
	free(w);
#else
	remove(path);
#endif
}

static void* open_library(const char* path) {
	for (int i = 0; i < MAX_LIBRARIES; ++i) {
		if (sLibraries[i].path && strcmp(sLibraries[i].path, path) == 0) {
			return sLibraries[i].handle;
		}
	}
	FILE* probe = u8_fopen(path, "rb");
	if (!probe) {
		set_error("core not found: %s", path);
		return NULL;
	}
	fclose(probe);
	void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
	if (!handle) {
		const char* why = dlerror();
		set_error("dlopen failed: %s", why ? why : "unknown");
		return NULL;
	}
	for (int i = 0; i < MAX_LIBRARIES; ++i) {
		if (!sLibraries[i].path) {
			size_t length = strlen(path) + 1;
			sLibraries[i].path = malloc(length);
			if (sLibraries[i].path) {
				memcpy(sLibraries[i].path, path, length);
				sLibraries[i].handle = handle;
			}
			break;
		}
	}
	return handle;
}

static bool load_api(const char* corePath) {
	void* h = open_library(corePath);
	if (!h) {
		return false;
	}
	RetroAPI loaded;
#define LOOKUP(name) \
	if (!(*(void**) &loaded.name = dlsym(h, "retro_" #name))) { \
		set_error("retro_%s missing from the core", #name); \
		return false; \
	}
	LOOKUP(set_environment)
	LOOKUP(set_video_refresh)
	LOOKUP(set_audio_sample)
	LOOKUP(set_audio_sample_batch)
	LOOKUP(set_input_poll)
	LOOKUP(set_input_state)
	LOOKUP(init)
	LOOKUP(deinit)
	LOOKUP(load_game)
	LOOKUP(unload_game)
	LOOKUP(run)
	LOOKUP(reset)
	LOOKUP(get_system_info)
	LOOKUP(get_system_av_info)
	LOOKUP(set_controller_port_device)
	LOOKUP(get_memory_data)
	LOOKUP(get_memory_size)
	LOOKUP(serialize_size)
	LOOKUP(serialize)
	LOOKUP(unserialize)
#undef LOOKUP
	*(void**) &loaded.pd_language = dlsym(h, "retro_pd_language");
	*(void**) &loaded.pd_scene = dlsym(h, "retro_pd_scene");
	*(void**) &loaded.pd_lights = dlsym(h, "retro_pd_lights");
	*(void**) &loaded.pd_battle_sprites = dlsym(h, "retro_pd_battle_sprites");
	*(void**) &loaded.pd_assist = dlsym(h, "retro_pd_assist");
	*(void**) &loaded.pd_assist_map = dlsym(h, "retro_pd_assist_map");
	*(void**) &loaded.pd_assist_zone = dlsym(h, "retro_pd_assist_zone");
	*(void**) &loaded.pd_companion_off = dlsym(h, "retro_pd_companion_off");
	*(void**) &loaded.pd_assist_request = dlsym(h, "retro_pd_assist_request");
	*(void**) &loaded.pd_hud_hidden = dlsym(h, "retro_pd_hud_hidden");
	*(void**) &loaded.pd_ds_layout = dlsym(h, "retro_pd_ds_layout");
	*(void**) &loaded.pd_zoom = dlsym(h, "retro_pd_zoom");
	*(void**) &loaded.pd_look = dlsym(h, "retro_pd_look");
	*(void**) &loaded.pd_difficulty = dlsym(h, "retro_pd_difficulty");
	*(void**) &loaded.pd_action = dlsym(h, "retro_pd_action");
	*(void**) &loaded.pd_weather_cart = dlsym(h, "retro_pd_weather_cart");
	*(void**) &loaded.pd_ambience = dlsym(h, "retro_pd_ambience");
	*(void**) &loaded.pd_follower = dlsym(h, "retro_pd_follower");
	*(void**) &loaded.pd_dynamic_weather = dlsym(h, "retro_pd_dynamic_weather");
	*(void**) &loaded.pd_nature = dlsym(h, "retro_pd_nature");
	*(void**) &loaded.pd_ff_sound = dlsym(h, "retro_pd_ff_sound");
	*(void**) &loaded.pd_ff_sprites = dlsym(h, "retro_pd_ff_sprites");
	*(void**) &loaded.pd_ff_audio = dlsym(h, "retro_pd_ff_audio");
	*(void**) &loaded.pd_dock = dlsym(h, "retro_pd_dock");
	*(void**) &loaded.pd_dock_open = dlsym(h, "retro_pd_dock_open");
	*(void**) &loaded.pd_dock_is_open = dlsym(h, "retro_pd_dock_is_open");
	*(void**) &loaded.pd_dock_pixels = dlsym(h, "retro_pd_dock_pixels");
	*(void**) &loaded.pd_dock_touch = dlsym(h, "retro_pd_dock_touch");
	if (!loaded.pd_dock || !loaded.pd_dock_open || !loaded.pd_dock_is_open || !loaded.pd_dock_pixels || !loaded.pd_dock_touch) {
		loaded.pd_dock = NULL;
		loaded.pd_dock_open = NULL;
		loaded.pd_dock_is_open = NULL;
		loaded.pd_dock_pixels = NULL;
		loaded.pd_dock_touch = NULL;
	}
	*(void**) &loaded.pd_coop_available = dlsym(h, "retro_pd_coop_available");
	*(void**) &loaded.pd_coop_frame = dlsym(h, "retro_pd_coop_frame");
	*(void**) &loaded.pd_coop_receive = dlsym(h, "retro_pd_coop_receive");
	*(void**) &loaded.pd_coop_stop = dlsym(h, "retro_pd_coop_stop");
	*(void**) &loaded.pd_coop_receive_slot = dlsym(h, "retro_pd_coop_receive_slot");
	*(void**) &loaded.pd_coop_focus = dlsym(h, "retro_pd_coop_focus");
	*(void**) &loaded.pd_events = dlsym(h, "retro_pd_events");
	*(void**) &loaded.pd_event_give = dlsym(h, "retro_pd_event_give");
	*(void**) &loaded.pd_coop_battle_in = dlsym(h, "retro_pd_coop_battle_in");
	*(void**) &loaded.pd_coop_battle_out = dlsym(h, "retro_pd_coop_battle_out");
	*(void**) &loaded.pd_coop_battle_link = dlsym(h, "retro_pd_coop_battle_link");
	if (!loaded.pd_coop_battle_in || !loaded.pd_coop_battle_out || !loaded.pd_coop_battle_link) {
		loaded.pd_coop_battle_in = NULL;
		loaded.pd_coop_battle_out = NULL;
		loaded.pd_coop_battle_link = NULL;
	}
	if (!loaded.pd_coop_available || !loaded.pd_coop_frame || !loaded.pd_coop_receive || !loaded.pd_coop_stop) {
		loaded.pd_coop_available = NULL;
		loaded.pd_coop_frame = NULL;
		loaded.pd_coop_receive = NULL;
		loaded.pd_coop_stop = NULL;
	}
	api = loaded;
	return true;
}

/* libretro hands callbacks no context: one core per process. */
static LRCore* sCore;

/* CAPSULE_CORE_LOG (a file's path, the PC's capsule/coeur.log): the core's messages and the bridge's steps there too,
 * each line written at once (a crash keeps what came before it). */
static FILE* log_file(void) {
	static FILE* file;
	static bool tried;
	if (!tried) {
		tried = true;
#ifdef _WIN32
		/* (the process's environment as set after start: the CRT's copy is the start's) */
		static char buf[1024];
		const char* path = GetEnvironmentVariableA("CAPSULE_CORE_LOG", buf, sizeof buf) ? buf : NULL;
#else
		const char* path = getenv("CAPSULE_CORE_LOG");
#endif
		if (path && *path) file = u8_fopen(path, "w");
#ifdef __APPLE__
		else file = stderr; /* (iOS: the app's journal, Documents/PokeDaisy/journal.txt) */
#endif
	}
	return file;
}

static void bridge_log(const char* fmt, ...) {
	FILE* file = log_file();
	if (!file) return;
	va_list args;
	va_start(args, fmt);
	fputs("[capsule] ", file);
	vfprintf(file, fmt, args);
	fputc('\n', file);
	fflush(file);
	va_end(args);
}

#ifdef _WIN32
/* A crash in a core: its code and where (module + offset), into the log before the process goes. */
static LONG CALLBACK crash_log(EXCEPTION_POINTERS* info) {
	DWORD code = info->ExceptionRecord->ExceptionCode;
	if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_STACK_OVERFLOW &&
	    code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != 0xC0000409 /* stack buffer overrun / abort */) {
		return EXCEPTION_CONTINUE_SEARCH;
	}
	void* at = info->ExceptionRecord->ExceptionAddress;
	HMODULE module = NULL;
	char name[MAX_PATH] = "?";
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR) at, &module))
		GetModuleFileNameA(module, name, sizeof name);
	bridge_log("exception 0x%08lx at %p (%s +0x%llx)", (unsigned long) code, at, name,
	           (unsigned long long) ((uintptr_t) at - (uintptr_t) module));
	return EXCEPTION_CONTINUE_SEARCH;
}
#endif

static void core_log(enum retro_log_level level, const char* fmt, ...) {
	if (level < RETRO_LOG_INFO) {
		return;
	}
	va_list args;
	va_start(args, fmt);
	FILE* file = log_file();
	if (file) {
		va_list copy;
		va_copy(copy, args);
		vfprintf(file, fmt, copy);
		fflush(file);
		va_end(copy);
	}
	vfprintf(stderr, fmt, args);
	va_end(args);
}

/* The context's OpenGL (ES) version, as major * 10 + minor (0: none current). */
static int lr_gl_version(void) {
	void (*get)(unsigned, int*) = (void (*)(unsigned, int*)) lr_gl_proc("glGetIntegerv");
	if (!get) return 0;
	int major = 0, minor = 0;
	get(0x821B /* GL_MAJOR_VERSION */, &major);
	get(0x821C /* GL_MINOR_VERSION */, &minor);
	return major * 10 + minor;
}

static uintptr_t hw_framebuffer(void) { return lr_gl_framebuffer(); }
static retro_proc_address_t hw_proc(const char* name) { return (retro_proc_address_t) lr_gl_proc(name); }

/* Vulkan rather than OpenGL: on iOS (no desktop OpenGL there; MoltenVK), and for the tests with CAPSULE_VULKAN set. */
static bool prefer_vulkan(void) {
#if defined(__APPLE__)
	return true;
#elif defined(_WIN32)
	return false;
#else
	const char* v = getenv("CAPSULE_VULKAN");
	return v && *v && *v != '0';
#endif
}

/* The 3DS core's options (Azahar's "citra_" keys) Capsule sets: no JIT where the system forbids it (iOS). */

static int sScale3ds = 1;

void lr_set_3ds_scale(int scale) { sScale3ds = scale >= 1 && scale <= 3 ? scale : 1; }

static const char* core_option(const char* key) {
	if (prefer_vulkan() && !strcmp(key, "citra_graphics_api")) return "Vulkan";
	/* (both screens always: one at a time is the bridge's, lr_3ds_screen.c) */
	if (!strcmp(key, "citra_layout_option")) return "default";
	if (!strcmp(key, "citra_swap_screen")) return "Top";
	/* HD: the 3D drawn at 2x or 3x (the apps' choice, lr_set_3ds_scale) */
	if (!strcmp(key, "citra_resolution_factor")) {
		static const char* const SCALE[4] = {"1", "1", "2", "3"};
		return SCALE[sScale3ds];
	}
#if defined(__APPLE__)
	if (!strcmp(key, "citra_use_cpu_jit")) return "disabled";
	if (!strcmp(key, "citra_use_fastinterp")) return "enabled";
	if (!strcmp(key, "citra_use_shader_jit")) return "disabled";
#endif
#if defined(__ANDROID__)
	/* Azahar picks Vulkan on Android by itself; the bridge's GPU is OpenGL ES 3.2 */
	if (!strcmp(key, "citra_graphics_api")) return "OpenGL";
#endif
	(void) key;
	return NULL;
}

static struct {
	const uint8_t* ptr;
	uint64_t start, len;
} sMaps[64];
static unsigned sMapCount;


/* (diagnostics, the PC's with its core log, F9 in a 3DS game: its memory (its FCRAM: the assistant's research, the
   bag's place) into <log>-ram.bin, and both screens as they are into <log>-ecran-<n>.ppm) */
static void debug_dump(const LRCore* core) {
	char buf[1024];
#ifdef _WIN32
	const char* log = GetEnvironmentVariableA("CAPSULE_CORE_LOG", buf, sizeof buf) ? buf : NULL;
#else
	const char* log = getenv("CAPSULE_CORE_LOG");
	(void) buf;
#endif
	if (!log || !*log) return;
	static int n;
	char path[1100];
	snprintf(path, sizeof path, "%s-ecran-%d.ppm", log, ++n);
	FILE* f = u8_fopen(path, "wb");
	if (f) {
		fprintf(f, "P6\n%u %u\n255\n", core->width, core->height);
		for (size_t i = 0; i < (size_t) core->width * core->height; i++) fwrite(core->rgba + i * 4, 1, 3, f);
		fclose(f);
	}
	snprintf(path, sizeof path, "%s-ram.bin", log);
	f = u8_fopen(path, "wb");
	if (!f) return;
	const uint8_t* ram = api.get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
	const size_t size = api.get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
	if (ram && size) fwrite(ram, 1, size, f);
	fclose(f);
	bridge_log("dump %d: %s", n, path);
}

void lr_debug_dump(LRCore* core) {
	if (core && core->azahar) debug_dump(core);
}

static bool environment(unsigned cmd, void* data) {
	LRCore* core = sCore;
	switch (cmd) {
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
		enum retro_pixel_format format = *(const enum retro_pixel_format*) data;
		if (format != RETRO_PIXEL_FORMAT_RGB565 && format != RETRO_PIXEL_FORMAT_XRGB8888 &&
		    format != RETRO_PIXEL_FORMAT_0RGB1555) {
			return false;
		}
		if (core) {
			core->format = format;
		}
		return true;
	}
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*(const char**) data = core ? core->dataDir : NULL;
		return core != NULL;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*(bool*) data = true;
		return true;
	case RETRO_ENVIRONMENT_GET_AUDIO_VIDEO_ENABLE: /* bit 0 video, bit 1 audio */
		if (data) *(int*) data = sCore && sCore->hideVideo ? 2 : 3;
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		((struct retro_log_callback*) data)->log = core_log;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		struct retro_variable* variable = data;
		if (core && variable->key && strcmp(variable->key, "pokedaisy_panel") == 0 && core->panel) {
			variable->value = core->panel;
			return true;
		}
		variable->value = variable->key ? core_option(variable->key) : NULL;
		return variable->value != NULL;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool*) data = core && core->variablesChanged;
		if (core) {
			core->variablesChanged = false;
		}
		return true;
	case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:
		*(unsigned*) data = prefer_vulkan() ? (unsigned) RETRO_HW_CONTEXT_VULKAN : (unsigned) lr_gl_context_type();
		return true;
	case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE:
		lr_vk_set_negotiation(data);
		return true;
	case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:
		*(const void**) data = lr_vk_interface();
		return lr_vk_interface() != NULL;
	case RETRO_ENVIRONMENT_SET_HW_RENDER: {
		/* The GPU the core asks for: this platform's (GLES 3 or GL 3.3 core), drawn off screen and read back. */
		struct retro_hw_render_callback* hw = data;
		if (hw->context_type == RETRO_HW_CONTEXT_VULKAN) {
			/* Vulkan: the device is made after load_game (the core's negotiation interface comes after this) */
			bridge_log("the core asks for Vulkan");
			if (!core || !lr_vk_available()) {
				bridge_log("no Vulkan here");
				return false;
			}
			core->vk = true;
			core->hwRender = *hw;
			return true;
		}
		const bool same = (int) hw->context_type == lr_gl_context_type() ||
		                  (hw->context_type == RETRO_HW_CONTEXT_OPENGLES_VERSION && lr_gl_context_type() == RETRO_HW_CONTEXT_OPENGLES3);
		bridge_log("the core asks for a GPU: type %d (this platform's: %d)", (int) hw->context_type, lr_gl_context_type());
		if (!core || !same) {
			return false;
		}
		if (!core->hw && !lr_gl_create(MAX_WIDTH, MAX_HEIGHT)) {
			bridge_log("no GPU context");
			return false;
		}
		lr_gl_make_current();
		const int have = lr_gl_version(), want = (int) hw->version_major * 10 + (int) hw->version_minor;
		lr_gl_release();
		bridge_log("GPU context made: version %d.%d (the core wants %d.%d)", have / 10, have % 10, want / 10, want % 10);
		if (have < want) {
			/* Its renderer would call what this GPU (or its driver) lacks: refused, the game doesn't start - no crash. */
			bridge_log("this GPU's OpenGL is too old for this core");
			set_error("Ta carte graphique (ou son pilote) est trop ancienne pour ce jeu : il faut OpenGL %d.%d. Mets à jour le pilote graphique.", want / 10, want % 10);
			lr_gl_destroy();
			return false;
		}
		core->hw = true;
		hw->get_current_framebuffer = hw_framebuffer;
		hw->get_proc_address = hw_proc;
		core->hwRender = *hw;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
	case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
		return true;
	case RETRO_ENVIRONMENT_SET_MEMORY_MAPS: {
		/* The core's memory by its own addresses (kept; a 3DS game's heap isn't among them: RETRO_MEMORY_SYSTEM_RAM) */
		const struct retro_memory_map* map = data;
		sMapCount = 0;
		for (unsigned i = 0; map && i < map->num_descriptors && sMapCount < 64; i++) {
			const struct retro_memory_descriptor* d = &map->descriptors[i];
			if (!d->ptr || !d->len) continue;
			sMaps[sMapCount].ptr = (const uint8_t*) d->ptr + d->offset;
			sMaps[sMapCount].start = d->start;
			sMaps[sMapCount].len = d->len;
			sMapCount++;
		}
		return true;
	}
	default:
		return false;
	}
}

/* ---- how fast a 3DS game goes: every 600 frames into the log (the real time, the core's, the picture's read, the
   assistant's) ---- */
static double now_ms(void) {
#ifdef _WIN32
	static LARGE_INTEGER f;
	LARGE_INTEGER c;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&c);
	return (double) c.QuadPart * 1000.0 / (double) f.QuadPart;
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
#endif
}

static struct {
	double start, run, runMax, read, assist, assistMax;
	unsigned frames, slow, assists;
} perf;

static void perf_frame(double ms) {
	if (!perf.frames) perf.start = now_ms() - ms;
	perf.frames++;
	perf.run += ms;
	if (ms > perf.runMax) perf.runMax = ms;
	if (ms > 1000.0 / 30) perf.slow++;
	if (perf.frames < 600) return;
	const double wall = now_ms() - perf.start;
	bridge_log("perf: %.1f fps (600 frames in %.1f s); core %.1f ms/frame (max %.0f, %u over 33 ms), read %.1f ms; "
	           "assistant %u calls %.1f ms (max %.0f)",
	           600 * 1000.0 / wall, wall / 1000, perf.run / 600, perf.runMax, perf.slow, perf.read / 600, perf.assists,
	           perf.assists ? perf.assist / perf.assists : 0.0, perf.assistMax);
	memset(&perf, 0, sizeof perf);
}

static void video_refresh(const void* data, unsigned width, unsigned height, size_t pitch) {
	LRCore* core = sCore;
	if (!core || !data || width == 0 || height == 0) {
		return; /* a duplicate frame: keep the last one */
	}
	if (data == RETRO_HW_FRAME_BUFFER_VALID) { /* drawn on the GPU: read back */
		static bool first = true;
		if (first) bridge_log("first GPU frame %ux%u", width, height);
		first = false;
		if (width > MAX_WIDTH) width = MAX_WIDTH;
		if (height > MAX_HEIGHT) height = MAX_HEIGHT;
		if (core->vk && !core->hideVideo) {
			if (lr_vk_read(core->rgba, width, height)) {
				core->width = width;
				core->height = height;
				core->pictures3ds++;
			}
		} else if (core->hw && !core->hideVideo) {
			const double r0 = now_ms();
			lr_gl_read(core->rgba, width, height);
			perf.read += now_ms() - r0;
			core->width = width;
			core->height = height;
			core->pictures3ds++;
			/* Now and then, how much of the picture isn't black (a black screen's cause: the core's or the read's). */
			static unsigned frames;
			if (frames++ % 600 == 0) {
				size_t lit = 0, n = (size_t) width * height;
				for (size_t i = 0; i < n; i += 7) lit += (core->rgba[i * 4] | core->rgba[i * 4 + 1] | core->rgba[i * 4 + 2]) > 16;
				bridge_log("GPU frame %u: %ux%u, %u%% not black", frames, width, height, (unsigned) (lit * 7 * 100 / (n ? n : 1)));
			}
		}
		return;
	}
	if (width > MAX_WIDTH) {
		width = MAX_WIDTH;
	}
	if (height > MAX_HEIGHT) {
		height = MAX_HEIGHT;
	}
	uint8_t* out = core->rgba;
	for (unsigned y = 0; y < height; ++y) {
		const uint8_t* row = (const uint8_t*) data + (size_t) y * pitch;
		uint8_t* dest = out + (size_t) y * width * 4;
		if (core->format == RETRO_PIXEL_FORMAT_XRGB8888) {
			const uint32_t* src = (const uint32_t*) row;
			for (unsigned x = 0; x < width; ++x) {
				uint32_t p = src[x];
				dest[x * 4] = (uint8_t) (p >> 16);
				dest[x * 4 + 1] = (uint8_t) (p >> 8);
				dest[x * 4 + 2] = (uint8_t) p;
				dest[x * 4 + 3] = 0xFF;
			}
		} else if (core->format == RETRO_PIXEL_FORMAT_RGB565) {
			const uint16_t* src = (const uint16_t*) row;
			for (unsigned x = 0; x < width; ++x) {
				uint16_t p = src[x];
				uint8_t r = (p >> 11) & 0x1F, g = (p >> 5) & 0x3F, b = p & 0x1F;
				dest[x * 4] = (uint8_t) ((r << 3) | (r >> 2));
				dest[x * 4 + 1] = (uint8_t) ((g << 2) | (g >> 4));
				dest[x * 4 + 2] = (uint8_t) ((b << 3) | (b >> 2));
				dest[x * 4 + 3] = 0xFF;
			}
		} else {
			const uint16_t* src = (const uint16_t*) row;
			for (unsigned x = 0; x < width; ++x) {
				uint16_t p = src[x];
				uint8_t r = (p >> 10) & 0x1F, g = (p >> 5) & 0x1F, b = p & 0x1F;
				dest[x * 4] = (uint8_t) ((r << 3) | (r >> 2));
				dest[x * 4 + 1] = (uint8_t) ((g << 3) | (g >> 2));
				dest[x * 4 + 2] = (uint8_t) ((b << 3) | (b >> 2));
				dest[x * 4 + 3] = 0xFF;
			}
		}
	}
	core->width = width;
	core->height = height;
}

static void ring_push(LRCore* core, const int16_t* data, size_t frames);

static size_t audio_batch(const int16_t* data, size_t frames) {
	LRCore* core = sCore;
	if (!core || !data || core->discardAudio) {
		return frames;
	}
	ring_push(core, data, frames);
	return frames;
}

static void ring_push(LRCore* core, const int16_t* data, size_t frames) {
	size_t write = atomic_load_explicit(&core->ringWrite, memory_order_relaxed);
	size_t read = atomic_load_explicit(&core->ringRead, memory_order_acquire);
	size_t space = RING_FRAMES - (write - read);
	size_t count = frames < space ? frames : space; /* the player is behind: drop the rest */
	for (size_t i = 0; i < count; ++i) {
		size_t at = (write + i) & RING_MASK;
		core->ring[at * 2] = data[i * 2];
		core->ring[at * 2 + 1] = data[i * 2 + 1];
	}
	atomic_store_explicit(&core->ringWrite, write + count, memory_order_release);
}

static void audio_sample(int16_t left, int16_t right) {
	int16_t frame[2] = { left, right };
	audio_batch(frame, 1);
}

static void input_poll(void) {
}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id) {
	LRCore* core = sCore;
	if (!core || port != 0) {
		return 0;
	}
	if (device == RETRO_DEVICE_JOYPAD) {
		unsigned keys = atomic_load_explicit(&core->keys, memory_order_relaxed);
		if (core->azahar) keys |= lr3ds_screen.keys; /* (a battle panel's action: its buttons, lr_3ds_screen.c) */
		if (id == RETRO_DEVICE_ID_JOYPAD_MASK) {
			return (int16_t) (keys & 0xFFFF);
		}
		return id < 16 ? (int16_t) ((keys >> id) & 1) : 0;
	}
	if (device == RETRO_DEVICE_ANALOG && index <= RETRO_DEVICE_INDEX_ANALOG_RIGHT && id <= RETRO_DEVICE_ID_ANALOG_Y) {
		return (int16_t) atomic_load(&core->analog[index * 2 + id]);
	}
	if (device == RETRO_DEVICE_POINTER && core->azahar) {
		/* one screen, a battle's taps: lr_3ds_screen.c's */
		int x = 0, y = 0;
		const bool down = atomic_load(&core->pointerDown) || atomic_load(&core->pointerLatch);
		const bool pressed = lr3ds_screen_pointer(down, atomic_load(&core->pointerX), atomic_load(&core->pointerY), &x, &y);
		static int loggedTap;
		if (lr3ds_screen.tapFrames > 3 && id == RETRO_DEVICE_ID_POINTER_PRESSED && loggedTap != lr3ds_screen.tapX * 1000 + lr3ds_screen.tapY) {
			loggedTap = lr3ds_screen.tapX * 1000 + lr3ds_screen.tapY;
			bridge_log("battle panel: the core reads the tap (%d, %d), pressed %d", x, y, pressed);
		}
		if (lr3ds_screen.tapFrames == 0) loggedTap = 0;
		switch (id) {
		case RETRO_DEVICE_ID_POINTER_X: return (int16_t) x;
		case RETRO_DEVICE_ID_POINTER_Y: return (int16_t) y;
		case RETRO_DEVICE_ID_POINTER_PRESSED:
		case RETRO_DEVICE_ID_POINTER_COUNT:
			atomic_store(&core->pointerPolled, true);
			return pressed ? 1 : 0;
		default: return 0;
		}
	}
	if (device == RETRO_DEVICE_POINTER) {
		switch (id) {
		case RETRO_DEVICE_ID_POINTER_X: return (int16_t) atomic_load(&core->pointerX);
		case RETRO_DEVICE_ID_POINTER_Y: return (int16_t) atomic_load(&core->pointerY);
		case RETRO_DEVICE_ID_POINTER_PRESSED:
		case RETRO_DEVICE_ID_POINTER_COUNT:
			atomic_store(&core->pointerPolled, true);
			return atomic_load(&core->pointerDown) || atomic_load(&core->pointerLatch) ? 1 : 0;
		default: return 0;
		}
	}
	return 0;
}

static uint8_t* read_file(const char* path, size_t* sizeOut, size_t maxSize) {
	*sizeOut = 0;
	FILE* f = path ? u8_fopen(path, "rb") : NULL;
	if (!f) {
		return NULL;
	}
	uint8_t* data = NULL;
	if (fseek(f, 0, SEEK_END) == 0) {
		long size = ftell(f);
		if (size > 0 && (size_t) size <= maxSize && fseek(f, 0, SEEK_SET) == 0) {
			data = malloc((size_t) size);
			if (data && fread(data, 1, (size_t) size, f) == (size_t) size) {
				*sizeOut = (size_t) size;
			} else {
				free(data);
				data = NULL;
			}
		}
	}
	fclose(f);
	return data;
}

static bool write_file_atomically(const char* path, const uint8_t* data, size_t size) {
	size_t length = strlen(path);
	char* temporary = malloc(length + 5);
	if (!temporary) {
		return false;
	}
	memcpy(temporary, path, length);
	memcpy(temporary + length, ".tmp", 5);
	FILE* f = u8_fopen(temporary, "wb");
	bool ok = f && fwrite(data, 1, size, f) == size;
	if (f) {
		ok = fclose(f) == 0 && ok;
	}
	ok = ok && u8_replace(temporary, path);
	if (!ok) {
		u8_remove(temporary);
	}
	free(temporary);
	return ok;
}

static char* copy_string(const char* text) {
	if (!text) {
		return NULL;
	}
	size_t length = strlen(text) + 1;
	char* copy = malloc(length);
	if (copy) {
		memcpy(copy, text, length);
	}
	return copy;
}

static void free_core(LRCore* core) {
	if (!core) {
		return;
	}
	free(core->rom);
	free(core->savePath);
	free(core->dataDir);
	free(core->user3ds);
	free(core->panel);
	free(core->lastSave);
	free(core->rgba);
	free(core);
}

void lr_set_panel(LRCore* core, const char* panel) {
	if (!core || !panel || (core->panel && strcmp(core->panel, panel) == 0)) {
		return;
	}
	char* copy = copy_string(panel);
	if (!copy) {
		return;
	}
	free(core->panel);
	core->panel = copy;
	core->variablesChanged = true;
}

LRCore* lr_create(const char* corePath, const char* romPath, const char* savePath, const char* dataDir,
                  const char* panel) {
	sError[0] = '\0';
	if (sCore) {
		set_error("a game is already running");
		return NULL;
	}
	if (!romPath || !corePath || !load_api(corePath)) {
		if (!sError[0]) {
			set_error("no core or ROM given");
		}
		return NULL;
	}
	LRCore* core = calloc(1, sizeof(*core));
	if (!core) {
		return NULL;
	}
	core->format = RETRO_PIXEL_FORMAT_0RGB1555;
	/* A core that maps the file itself (the DS one: carts run to 512 MB) gets
	 * only its path; the others get its bytes. */
	struct retro_system_info system;
	memset(&system, 0, sizeof(system));
	api.get_system_info(&system);
	bool wantsPath = system.need_fullpath;
	if (wantsPath) {
		/* (its size only: 64-bit, a 3DS ROM can be over 2 GB - Ultra Sun / Moon's 3.7) */
		FILE* f = u8_fopen(romPath, "rb");
		if (f) {
#ifdef _WIN32
			const long long size = _fseeki64(f, 0, SEEK_END) == 0 ? _ftelli64(f) : -1;
#else
			const long long size = fseeko(f, 0, SEEK_END) == 0 ? (long long) ftello(f) : -1;
#endif
			fclose(f);
			if (size > 0) {
				core->romSize = (size_t) size;
				core->rom = malloc(1); /* a placeholder: nothing is read */
			}
		}
	} else {
		core->rom = read_file(romPath, &core->romSize, 0x4000000);
	}
	core->savePath = copy_string(savePath);
	core->dataDir = copy_string(dataDir ? dataDir : ".");
	core->panel = copy_string(panel);
	core->rgba = calloc((size_t) MAX_WIDTH * MAX_HEIGHT, 4);
	if (!core->rom || !core->rgba || !core->dataDir) {
		set_error(core->rom ? "out of memory" : "could not read the ROM file (%s)", romPath);
		free_core(core);
		return NULL;
	}
	if (dataDir) {
		mkdir(dataDir, 0755);
	}

	sCore = core;
#ifdef _WIN32
	static bool handler;
	if (!handler && log_file()) {
		handler = true;
		AddVectoredExceptionHandler(1, crash_log);
	}
#endif
	api.set_environment(environment);
	api.set_video_refresh(video_refresh);
	api.set_audio_sample(audio_sample);
	api.set_audio_sample_batch(audio_batch);
	api.set_input_poll(input_poll);
	api.set_input_state(input_state);
	api.init();

	core->azahar = system.library_name && !strncmp(system.library_name, "Azahar", 6);
	lr3ds_log = bridge_log;
	lr3ds_screen.bottom = false;
	lr3ds_screen.action = -1;
	lr3ds_screen.tapFrames = 0;
	/* A 3DS game: its save (one file, the apps' sync) back into Azahar's folder before it starts */
	if (system.library_name && !strncmp(system.library_name, "Azahar", 6) && core->savePath && core->dataDir &&
	    lr3ds_title(romPath, &core->title3ds)) {
		size_t n = strlen(core->dataDir) + 16;
		core->user3ds = malloc(n);
		if (core->user3ds) {
			snprintf(core->user3ds, n, "%s/Azahar", core->dataDir);
			lr3ds_restore(core->user3ds, core->title3ds, core->savePath);
			{ /* (Sun / Moon / Ultra: their battle screens, lr_3ds_screen.c) */
				const uint32_t g = (uint32_t) core->title3ds;
				lr3ds_screen.gen7 = g == 0x00164800 || g == 0x00175E00 || g == 0x001B5000 || g == 0x001B5100;
				lr3ds_screen.oras = g == 0x0011C400 || g == 0x0011C500;
			}
			bridge_log("3DS save: title %016llx", (unsigned long long) core->title3ds);
		}
	}
	struct retro_game_info info = { romPath, wantsPath ? NULL : core->rom, wantsPath ? 0 : core->romSize, NULL };
	bridge_log("core %s (%s %s), game %s, %zu bytes", corePath, system.library_name ? system.library_name : "?",
	           system.library_version ? system.library_version : "", romPath, core->romSize);
	const bool loaded = api.load_game(&info);
	bridge_log("load_game: %s", loaded ? "yes" : "no");
	if (!loaded) {
		if (!sError[0]) set_error("the core refused the ROM (%zu bytes)", core->romSize);
		api.deinit();
		sCore = NULL;
		free_core(core);
		return NULL;
	}
	api.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
	if (core->vk) { /* the Vulkan device (the core's create_device), then the core's context_reset */
		if (!lr_vk_create()) {
			bridge_log("no Vulkan device");
			set_error("Vulkan n'a pas pu démarrer sur cet appareil");
			api.unload_game();
			api.deinit();
			sCore = NULL;
			free_core(core);
			return NULL;
		}
		bridge_log("Vulkan device: %s", lr_vk_device_name());
		if (core->hwRender.context_reset) core->hwRender.context_reset();
		bridge_log("context_reset done");
	}
	if (core->hw && core->hwRender.context_reset) { /* the GPU's context is the core's now */
		lr_gl_make_current();
		bridge_log("context_reset");
		core->hwRender.context_reset();
		bridge_log("context_reset done");
		lr_gl_release(); /* the frames may run on another thread: each takes it (lr_run_frame_hidden) */
	}

	struct retro_system_av_info av;
	memset(&av, 0, sizeof(av));
	api.get_system_av_info(&av);
	core->audioRate = av.timing.sample_rate > 0 ? (unsigned) (av.timing.sample_rate + 0.5) : 32768;
	core->fps = av.timing.fps > 0 ? av.timing.fps : 59.7275;
	core->width = av.geometry.base_width;
	core->height = av.geometry.base_height;

	/* The battery save goes into the core's memory now, before the first frame. */
	uint8_t* sram = api.get_memory_data(RETRO_MEMORY_SAVE_RAM);
	size_t sramSize = api.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	if (sram && sramSize) {
		size_t fileSize = 0;
		uint8_t* saved = read_file(core->savePath, &fileSize, 0x200000);
		if (saved) {
			memcpy(sram, saved, fileSize < sramSize ? fileSize : sramSize);
			core->lastSave = saved;
			core->lastSaveSize = fileSize;
		}
	}
	return core;
}

void lr_destroy(LRCore* core) {
	if (!core || core != sCore) {
		return;
	}
	lr_flush_save(core);
	if (core->hw) {
		lr_gl_make_current();
		if (core->hwRender.context_destroy) core->hwRender.context_destroy();
	}
	if (core->vk && core->hwRender.context_destroy) core->hwRender.context_destroy();
	api.unload_game();
	api.deinit();
	if (core->hw) lr_gl_destroy();
	if (core->vk) lr_vk_destroy();
	sCore = NULL;
	free_core(core);
}

void lr_reset(LRCore* core) {
	if (core && core == sCore) {
		api.reset();
		atomic_store(&core->ringFlush, true);
	}
}

void lr_run_frame(LRCore* core, bool discardAudio) { lr_run_frame_hidden(core, discardAudio, false); }

void lr_run_frame_hidden(LRCore* core, bool discardAudio, bool hideVideo) {
	if (!core || core != sCore) {
		return;
	}
	core->discardAudio = discardAudio;
	core->hideVideo = hideVideo;
	/* LOOK AROUND: the right stick moves EXPAND's window (a GBA game) */
	if (api.pd_look && !core->azahar) api.pd_look(atomic_load(&core->analog[2]), atomic_load(&core->analog[3]));
	if (core->hw) lr_gl_make_current();
	const double t0 = now_ms();
	api.run();
	if (core->azahar) {
		perf_frame(now_ms() - t0);
		/* The battle panel's steps go with the frames run, not the pictures: with Vulkan (iOS) the core may hand no new
		   picture for a while (a still battle menu), and the action then waited for ever ("Capsule s'en occupe"). The
		   screens are told from the last picture. */
		lr3ds_screen_frame(core->width && core->height ? core->rgba : NULL, core->width, core->height);
		static unsigned runs, pics;
		if (++runs % 600 == 0) {
			bridge_log("3DS: %u pictures in 600 frames run", core->pictures3ds - pics);
			pics = core->pictures3ds;
		}
	}
	core->discardAudio = false;
	core->hideVideo = false;
	if (core->hw) lr_gl_release(); /* the next frame, or the game's end, may come from another thread */
	if (atomic_exchange(&core->pointerPolled, false)) {
		atomic_store(&core->pointerLatch, false);
	}
}

void lr_set_keys(LRCore* core, uint32_t keys) {
	if (core && !core->azahar && api.pd_zoom && (keys & (1u << 15)) && !(core->lastKeys & (1u << 15))) {
		/* the right stick clicked: zoomed out (more of the map), or back */
		core->stickZoomOut = !core->stickZoomOut;
		lr_zoom(core, core->userZoom);
	}
	if (core && !core->azahar) core->lastKeys = keys;
	if (core && core->azahar) {
		/* one screen: L3 shows the other one (the core never sees it) */
		if ((keys & (1u << 14)) && !(core->lastKeys & (1u << 14)) && lr3ds_screen.single)
			lr3ds_screen.bottom = !lr3ds_screen.bottom;
		core->lastKeys = keys;
		keys &= ~(1u << 14);
	}
	if (core) {
		atomic_store_explicit(&core->keys, keys, memory_order_relaxed);
	}
}

void lr_set_single_screen(LRCore* core, bool single) {
	(void) core;
	lr3ds_screen.single = single;
	if (!single) lr3ds_screen.bottom = false;
}

void lr_battle_action(LRCore* core, int action) {
	if (core && core->azahar) {
		bridge_log("battle panel: picture %ux%u, vk %d", core->width, core->height, core->vk);
		lr3ds_screen_action(action);
	}
}

int lr_battle_menu(const LRCore* core) {
	if (!core || !core->azahar) return 0;
	return lr3ds_screen.menu + (lr3ds_screen.single && lr3ds_screen.bottom ? 16 : 0) + (lr3ds_screen.action >= 0 ? 32 : 0) +
	       (lr3ds_screen.failFrames > 0 ? 64 + (lr3ds_screen.failMenu << 8) : 0);
}

void lr_set_analog(LRCore* core, int stick, int x, int y) {
	if (!core || stick < 0 || stick > 1) {
		return;
	}
	x = x < -0x7FFF ? -0x7FFF : x > 0x7FFF ? 0x7FFF : x;
	y = y < -0x7FFF ? -0x7FFF : y > 0x7FFF ? 0x7FFF : y;
	atomic_store(&core->analog[stick * 2], x);
	atomic_store(&core->analog[stick * 2 + 1], y);
}

void lr_set_pointer(LRCore* core, bool pressed, int x, int y) {
	if (!core) {
		return;
	}
	if (x < -0x7FFF) {
		x = -0x7FFF;
	}
	if (x > 0x7FFF) {
		x = 0x7FFF;
	}
	if (y < -0x7FFF) {
		y = -0x7FFF;
	}
	if (y > 0x7FFF) {
		y = 0x7FFF;
	}
	if (!pressed) {
		/* Lifted: the last place stays, for a tap the core has not seen yet. */
		atomic_store(&core->pointerDown, false);
		return;
	}
	atomic_store(&core->pointerX, x);
	atomic_store(&core->pointerY, y);
	atomic_store(&core->pointerLatch, true);
	atomic_store(&core->pointerDown, true);
}

const uint8_t* lr_video_buffer(const LRCore* core) {
	if (core && core->azahar) {
		unsigned w, h;
		const uint8_t* v = lr3ds_screen_view(core->rgba, core->width, core->height, &w, &h);
		if (v) return v;
	}
	return core ? core->rgba : NULL;
}

unsigned lr_video_width(const LRCore* core) {
	if (core && core->azahar && lr3ds_screen.single && lr3ds_screen_scale(core->width, core->height))
		return (lr3ds_screen.bottom ? 320 : 400) * (unsigned) lr3ds_screen_scale(core->width, core->height);
	return core ? core->width : 0;
}

unsigned lr_video_height(const LRCore* core) {
	if (core && core->azahar && lr3ds_screen.single && lr3ds_screen_scale(core->width, core->height))
		return 240 * (unsigned) lr3ds_screen_scale(core->width, core->height);
	return core ? core->height : 0;
}

unsigned lr_audio_rate(const LRCore* core) {
	return core ? core->audioRate : 32768;
}

double lr_frame_rate(const LRCore* core) {
	return core ? core->fps : 59.7275;
}

unsigned lr_frame_rate_milli(const LRCore* core) {
	return (unsigned) (lr_frame_rate(core) * 1000.0 + 0.5);
}

size_t lr_audio_read(LRCore* core, int16_t* out, size_t frames) {
	if (!core || !out) {
		return 0;
	}
	size_t read = atomic_load_explicit(&core->ringRead, memory_order_relaxed);
	size_t write = atomic_load_explicit(&core->ringWrite, memory_order_acquire);
	if (atomic_exchange(&core->ringFlush, false)) {
		atomic_store_explicit(&core->ringRead, write, memory_order_release);
		return 0;
	}
	size_t available = write - read;
	if (frames > available) {
		frames = available;
	}
	for (size_t i = 0; i < frames; ++i) {
		size_t at = (read + i) & RING_MASK;
		out[i * 2] = core->ring[at * 2];
		out[i * 2 + 1] = core->ring[at * 2 + 1];
	}
	atomic_store_explicit(&core->ringRead, read + frames, memory_order_release);
	return frames;
}

size_t lr_audio_queued(const LRCore* core) {
	if (!core) {
		return 0;
	}
	size_t write = atomic_load_explicit(&((LRCore*) core)->ringWrite, memory_order_acquire);
	size_t read = atomic_load_explicit(&((LRCore*) core)->ringRead, memory_order_acquire);
	return write - read;
}

bool lr_flush_save(LRCore* core) {
	if (!core || core != sCore || !core->savePath) {
		return false;
	}
	if (core->user3ds) {
		return lr3ds_flush(core->user3ds, core->title3ds, core->savePath);
	}
	uint8_t* sram = api.get_memory_data(RETRO_MEMORY_SAVE_RAM);
	size_t size = api.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	if (!sram || size == 0) {
		return true; /* the cartridge has no battery save */
	}
	if (core->lastSave && core->lastSaveSize == size && memcmp(core->lastSave, sram, size) == 0) {
		return true;
	}
	if (!core->lastSave) {
		/* Never write a save the game has not touched: all 0x00 or all 0xFF. */
		bool blank = true;
		for (size_t i = 1; i < size && blank; ++i) {
			blank = sram[i] == sram[0];
		}
		if (blank && (sram[0] == 0x00 || sram[0] == 0xFF)) {
			return true;
		}
	}
	if (!write_file_atomically(core->savePath, sram, size)) {
		return false;
	}
	uint8_t* copy = realloc(core->lastSave, size);
	if (copy) {
		memcpy(copy, sram, size);
		core->lastSave = copy;
		core->lastSaveSize = size;
	}
	return true;
}

bool lr_save_state(LRCore* core, const char* path) {
	if (!core || core != sCore || !path) {
		return false;
	}
	size_t size = api.serialize_size();
	uint8_t* data = size ? malloc(size) : NULL;
	bool ok = data && api.serialize(data, size) && write_file_atomically(path, data, size);
	free(data);
	return ok;
}

bool lr_load_state(LRCore* core, const char* path) {
	if (!core || core != sCore || !path) {
		return false;
	}
	/* The battery save in memory must survive a state load, or the PC
	 * would go back to what it held when the state was made. */
	uint8_t* sram = api.get_memory_data(RETRO_MEMORY_SAVE_RAM);
	size_t sramSize = api.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	uint8_t* keep = sram && sramSize ? malloc(sramSize) : NULL;
	if (keep) {
		memcpy(keep, sram, sramSize);
	}
	size_t size = 0;
	uint8_t* data = read_file(path, &size, 0x4000000);
	bool ok = data && api.unserialize(data, size);
	free(data);
	if (keep) {
		uint8_t* now = api.get_memory_data(RETRO_MEMORY_SAVE_RAM);
		if (now && api.get_memory_size(RETRO_MEMORY_SAVE_RAM) == sramSize) {
			memcpy(now, keep, sramSize);
		}
		free(keep);
	}
	atomic_store(&core->ringFlush, true);
	return ok;
}

bool lr_coop_available(const LRCore* core) {
	return core && api.pd_coop_available && api.pd_coop_available() != 0;
}

bool lr_coop_frame(LRCore* core, uint32_t nowMs, uint8_t out[LR_COOP_PRESENCE_SIZE]) {
	return core && api.pd_coop_frame && api.pd_coop_frame(nowMs, out) != 0;
}

void lr_coop_receive(LRCore* core, const uint8_t* message, size_t length, uint32_t nowMs) {
	if (core && api.pd_coop_receive) {
		api.pd_coop_receive(message, length, nowMs);
	}
}

void lr_coop_receive_slot(LRCore* core, int slot, const uint8_t* message, size_t length, uint32_t nowMs) {
	if (!core) {
		return;
	}
	if (api.pd_coop_receive_slot) {
		api.pd_coop_receive_slot(slot, message, length, nowMs);
	} else if (slot == 0 && api.pd_coop_receive) {
		api.pd_coop_receive(message, length, nowMs);
	}
}

int lr_events(LRCore* core, char* out, int cap) { return core && api.pd_events ? api.pd_events(out, cap) : -1; }

int lr_event_give(LRCore* core, int id) { return core && api.pd_event_give ? api.pd_event_give(id) : 4; }

int lr_coop_focus(const LRCore* core) { return core && api.pd_coop_focus ? api.pd_coop_focus() : 0; }

void lr_coop_battle_in(LRCore* core, int type, const uint8_t* bytes, size_t length) {
	if (core && api.pd_coop_battle_in) {
		api.pd_coop_battle_in(type, bytes, length);
	}
}

int lr_coop_battle_out(LRCore* core, int* type, uint8_t* out, int capacity) {
	return core && api.pd_coop_battle_out ? api.pd_coop_battle_out(type, out, capacity) : 0;
}

void lr_coop_battle_link(LRCore* core, bool connected) {
	if (core && api.pd_coop_battle_link) {
		api.pd_coop_battle_link(connected ? 1 : 0);
	}
}

void lr_coop_stop(LRCore* core) {
	if (core && api.pd_coop_stop) {
		api.pd_coop_stop();
	}
}

bool lr_dock_available(const LRCore* core) {
	return core && api.pd_dock != NULL;
}

void lr_dock(LRCore* core, int width, int height) {
	if (core && api.pd_dock) {
		api.pd_dock(width, height);
	}
}

void lr_dock_open(LRCore* core, bool open) {
	if (core && api.pd_dock_open) {
		api.pd_dock_open(open ? 1 : 0);
	}
}

bool lr_dock_is_open(const LRCore* core) {
	return core && api.pd_dock_is_open && api.pd_dock_is_open() != 0;
}

const uint32_t* lr_dock_pixels(const LRCore* core, int* width, int* height, unsigned* serial) {
	if (!core || !api.pd_dock_pixels) {
		return NULL;
	}
	return api.pd_dock_pixels(width, height, serial);
}

void lr_dock_touch(LRCore* core, int x, int y, bool down) {
	if (core && api.pd_dock_touch) {
		api.pd_dock_touch(x, y, down ? 1 : 0);
	}
}

void lr_set_language(LRCore* core, const char* code) {
	if (core && api.pd_language) {
		api.pd_language(code);
	}
}

int lr_scene(const LRCore* core, int32_t* out, int count) {
	if (!core || !api.pd_scene || count <= 0) {
		return 0;
	}
	int values[LR_SCENE_VALUES];
	int n = api.pd_scene(values, count < LR_SCENE_VALUES ? count : LR_SCENE_VALUES);
	for (int i = 0; i < n; i++) {
		out[i] = values[i];
	}
	return n;
}

int lr_lights(const LRCore* core, float* out, int max) {
	if (!core || !api.pd_lights || max <= 0) {
		return 0;
	}
	return api.pd_lights(out, max < LR_LIGHTS_MAX ? max : LR_LIGHTS_MAX);
}

int lr_assist(LRCore* core, char* out, int cap) {
	if (core && core->user3ds) { /* a Pokémon 3DS game: the bridge's own (lr_3ds_assist.c) */
		const double t0 = now_ms();
		const int n = lr3ds_assist(api.get_memory_data(RETRO_MEMORY_SYSTEM_RAM), api.get_memory_size(RETRO_MEMORY_SYSTEM_RAM),
		                    core->user3ds, core->title3ds, out, cap);
		const double t = now_ms() - t0;
		perf.assist += t;
		if (t > perf.assistMax) perf.assistMax = t;
		perf.assists++;
		return n;
	}
	if (!core || !api.pd_assist)
		return -1;
	return api.pd_assist(out, cap);
}

void lr_companion_off(LRCore* core, bool off) {
	if (core && api.pd_companion_off)
		api.pd_companion_off(off ? 1 : 0);
}

void lr_zoom(LRCore* core, int step) {
	if (!core) return;
	core->userZoom = step;
	if (api.pd_zoom) api.pd_zoom(core->stickZoomOut ? (step > 0 ? 0 : step) - 2 : step);
}

void lr_difficulty(LRCore* core, int level) {
	if (core && api.pd_difficulty)
		api.pd_difficulty(level);
}

void lr_ds_layout(LRCore* core, bool small) {
	if (core && api.pd_ds_layout)
		api.pd_ds_layout(small ? 1 : 0);
}

void lr_hud_hidden(LRCore* core, bool hidden) {
	if (core && api.pd_hud_hidden)
		api.pd_hud_hidden(hidden ? 1 : 0);
}

int lr_action(LRCore* core, int action) {
	if (!core || !api.pd_action)
		return 0;
	return api.pd_action(action);
}

int lr_assist_request(LRCore* core, int* tab, int* slot) {
	if (!core || !api.pd_assist_request)
		return 0;
	return api.pd_assist_request(tab, slot);
}

int lr_assist_map(LRCore* core, uint32_t* out, int cap, int* w, int* h) {
	if (!core || !api.pd_assist_map)
		return 0;
	return api.pd_assist_map(out, cap, w, h);
}

int lr_assist_zone(LRCore* core, int x, int y, char* out, int cap) {
	if (!core || !api.pd_assist_zone || !out || cap <= 0)
		return -1;
	return api.pd_assist_zone(x, y, out, cap);
}

void lr_battle_sprites(LRCore* core, const char* ndsPath) {
	if (core && api.pd_battle_sprites) {
		api.pd_battle_sprites(ndsPath);
	}
}

void lr_weather_cart(LRCore* core, const char* ndsPath) {
	if (core && api.pd_weather_cart) {
		api.pd_weather_cart(ndsPath);
	}
}

void lr_ambience(LRCore* core, bool dsWeather, int seasons) {
	if (core && api.pd_ambience) {
		api.pd_ambience(dsWeather ? 1 : 0, seasons);
	}
}

void lr_dynamic_weather(LRCore* core, bool on) {
	if (core && api.pd_dynamic_weather) {
		api.pd_dynamic_weather(on ? 1 : 0);
	}
}

void lr_nature(LRCore* core, bool on) {
	if (core && api.pd_nature) {
		api.pd_nature(on ? 1 : 0);
	}
}

void lr_follower(LRCore* core, const char* ndsPath) {
	if (core && api.pd_follower) {
		api.pd_follower(ndsPath);
	}
}

void lr_ff_sprites(LRCore* core, bool on) {
	if (core && api.pd_ff_sprites)
		api.pd_ff_sprites(on);
}

bool lr_ff_sound(LRCore* core, bool on) {
	/* The core says whether the game can (on or not); the frontends take the answer as "FF sound runs now": off, the
	 * frames ran without their sound and nothing came in its place, so 1x ran silent and as fast as the machine. */
	bool can = core && api.pd_ff_sound && api.pd_ff_sound(on);
	return on && can;
}

void lr_ff_audio(LRCore* core) {
	if (!core || !api.pd_ff_audio) {
		return;
	}
	int16_t frame[2048 * 2];
	int n = api.pd_ff_audio(frame, 2048);
	if (n > 0) {
		ring_push(core, frame, (size_t) n);
	}
}
