

#pragma once

#if defined(RMX_PLATFORM_PS3)

#include <PSGL/psgl.h>
#include <PSGL/psglu.h>
#include <pthread.h>
#include <unistd.h>
#include <cell/audio.h>
#include <cell/pad.h>
#include <cell/keyboard.h>
#include <sys/event.h>
#include <sys/timer.h>
#include <time.h>
#include <stdint.h>
#include <sys/sys_time.h>

#define usleep sys_timer_usleep

typedef unsigned int Uint32;
typedef int SDL_Keycode;
typedef int SDL_bool;

void Shader_unbindCg();
inline void glUseProgram(GLuint p) { if (p == 0) Shader_unbindCg(); }

inline unsigned int SDL_GetTicks() {
	static unsigned long long start_us = 0;
	const unsigned long long now_us = (unsigned long long)sys_time_get_system_time();
	if (start_us == 0) start_us = now_us;
	return (unsigned int)((now_us - start_us) / 1000ULL);
}
typedef pthread_mutex_t SDL_mutex;
typedef pthread_cond_t SDL_cond;
typedef pthread_t SDL_Thread;
typedef int SDL_AudioDeviceID;
typedef int SDL_AudioStatus;
#define SDL_AUDIO_STOPPED 0
#define SDL_AUDIO_PLAYING 1
#define SDL_AUDIO_PAUSED 2
struct SDL_AudioSpec {
	int freq;
	int channels;
	int samples;
	int format;
	void(*callback)(void*, unsigned char*, int);
	void* userdata;
};
struct SDL_AudioCVT {
	int needed;
	int src_format;
	int dst_format;
	double rate_incr;
	unsigned char* buf;
	int len;
	int len_cvt;
	int len_mult;
	double len_ratio;
};
#define AUDIO_S16LSB 0
struct SDL_WindowEvent { int windowID; int event; int data1; int data2; };
struct SDL_Keysym { int sym; int scancode; int mod; };
struct SDL_KeyboardEvent { int type; SDL_Keysym keysym; int state; int repeat; };
struct SDL_TextInputEvent { int type; char text[32]; };
struct SDL_MessageBoxButtonData { uint32 flags; int buttonid; const char* text; };
struct SDL_MessageBoxData { uint32 flags; struct SDL_Window* window; const char* title; const char* message; int numbuttons; const SDL_MessageBoxButtonData* buttons; const void* colorScheme; };
struct SDL_MouseButtonEvent { int type; int button; int state; int x; int y; };
struct SDL_MouseWheelEvent { int type; int y; };
struct SDL_MouseMotionEvent { int type; int state; int x; int y; };
struct SDL_Event {
	int type;
	SDL_WindowEvent window;
	SDL_KeyboardEvent key;
	SDL_TextInputEvent text;
	SDL_MouseButtonEvent button;
	SDL_MouseWheelEvent wheel;
	SDL_MouseMotionEvent motion;
};
struct SDL_Window { int w, h; void* surface_buffer; };

inline SDL_mutex* SDL_CreateMutex() {
	SDL_mutex* m = new SDL_mutex;
	pthread_mutexattr_t attr;
	pthread_mutexattr_init(&attr);
	pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(m, &attr);
	pthread_mutexattr_destroy(&attr);
	return m;
}
inline void SDL_DestroyMutex(SDL_mutex* m) { pthread_mutex_destroy(m); delete m; }
inline void SDL_LockMutex(SDL_mutex* m) { pthread_mutex_lock(m); }
inline void SDL_UnlockMutex(SDL_mutex* m) { pthread_mutex_unlock(m); }
inline SDL_cond* SDL_CreateCond() { SDL_cond* c = new SDL_cond; pthread_cond_init(c, NULL); return c; }
inline void SDL_DestroyCond(SDL_cond* c) { pthread_cond_destroy(c); delete c; }
inline void SDL_CondSignal(SDL_cond* c) { pthread_cond_signal(c); }
inline void SDL_CondWait(SDL_cond* c, SDL_mutex* m) { pthread_cond_wait(c, m); }
inline int  SDL_CondWaitTimeout(SDL_cond* c, SDL_mutex* m, unsigned int ms) {
	sys_time_sec_t sec;
	sys_time_nsec_t nsec;
	sys_time_get_current_time(&sec, &nsec);
	struct timespec ts;
	ts.tv_sec = sec + ms / 1000;
	ts.tv_nsec = nsec + (ms % 1000) * 1000000;
	if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
	return pthread_cond_timedwait(c, m, &ts);
}
struct _SDL_PS3_ThreadStart { int(*f)(void*); void* d; };

static inline void* _SDL_PS3_ThreadTrampoline(void* p) {
	_SDL_PS3_ThreadStart s = *(_SDL_PS3_ThreadStart*)p;
	delete (_SDL_PS3_ThreadStart*)p;
	s.f(s.d);
	return NULL;
}

inline SDL_Thread* SDL_CreateThread(int(*f)(void*), const char* n, void* d) {
	SDL_Thread* t = new SDL_Thread;
	_SDL_PS3_ThreadStart* start = new _SDL_PS3_ThreadStart;
	start->f = f;
	start->d = d;

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 1024 * 1024);

	const int ret = pthread_create(t, &attr, _SDL_PS3_ThreadTrampoline, start);
	pthread_attr_destroy(&attr);
	if (ret != 0) {
		delete start;
		delete t;
		return nullptr;
	}
	return t;
}
inline void SDL_WaitThread(SDL_Thread* t, int* s) { pthread_join(*t, NULL); delete t; }
inline void* SDL_RWFromFile(const char* f, const char* m) { return 0; }
inline void SDL_RWclose(void* c) {}
inline size_t SDL_RWsize(void* c) { return 0; }
inline size_t SDL_RWtell(void* c) { return 0; }
inline size_t SDL_RWseek(void* c, long long p, int w) { return 0; }
inline size_t SDL_RWread(void* c, void* d, size_t s, size_t n) { return 0; }
#define RW_SEEK_SET 0
#define SDLK_SCANCODE_MASK (1<<30)
#define SDLK_KP_DIVIDE 0x40000054
#define SDLK_KP_MULTIPLY 0x40000055
#define SDLK_KP_PLUS 0x40000057
#define SDLK_KP_MINUS 0x40000056
#define KMOD_LCTRL 0x0040
#define KMOD_RCTRL 0x0080
#define KMOD_CTRL (KMOD_LCTRL | KMOD_RCTRL)
#define KMOD_LSHIFT 0x0001
#define KMOD_RSHIFT 0x0002
#define KMOD_SHIFT (KMOD_LSHIFT | KMOD_RSHIFT)
#define SDLK_LALT 0x400000e2
#define SDLK_RALT 0x400000e6
#define SDLK_RETURN 0x0d
#define SDLK_LSHIFT 0x400000e1
#define SDLK_RSHIFT 0x400000e5
#define SDLK_END 0x4000004d
#define SDLK_HOME 0x4000004a
#define SDLK_PAGEUP 0x4000004b
#define SDLK_PAGEDOWN 0x4000004e
#define SDLK_F1 0x4000003a
#define SDLK_F2 0x4000003b
#define SDLK_F3 0x4000003c
#define SDLK_F4 0x4000003d
#define SDLK_F5 0x4000003e
#define SDLK_F7 0x40000040
#define SDLK_F8 0x40000041
#define SDLK_F10 0x40000043
#define SDLK_F11 0x40000044
#define SDLK_PRINTSCREEN 0x40000046
#define SDLK_TAB '\t'
#define SDLK_SPACE ' '
#define SDLK_EXCLAIM '!'
#define SDLK_QUOTEDBL '"'
#define SDLK_HASH '#'
#define SDLK_PERCENT '%'
#define SDLK_DOLLAR '$'
#define SDLK_AMPERSAND '&'
#define SDLK_QUOTE '\''
#define SDLK_LEFTPAREN '('
#define SDLK_RIGHTPAREN ')'
#define SDLK_ASTERISK '*'
#define SDLK_PLUS '+'
#define SDLK_COMMA ','
#define SDLK_MINUS '-'
#define SDLK_PERIOD '.'
#define SDLK_SLASH '/'
#define SDLK_0 '0'
#define SDLK_1 '1'
#define SDLK_2 '2'
#define SDLK_3 '3'
#define SDLK_4 '4'
#define SDLK_5 '5'
#define SDLK_6 '6'
#define SDLK_7 '7'
#define SDLK_8 '8'
#define SDLK_9 '9'
#define SDLK_COLON ':'
#define SDLK_SEMICOLON ';'
#define SDLK_LESS '<'
#define SDLK_EQUALS '='
#define SDLK_GREATER '>'
#define SDLK_QUESTION '?'
#define SDLK_AT '@'
#define SDLK_LEFTBRACKET '['
#define SDLK_BACKSLASH '\\'
#define SDLK_RIGHTBRACKET ']'
#define SDLK_CARET '^'
#define SDLK_UNDERSCORE '_'
#define SDLK_BACKQUOTE '`'
#define SDLK_a 'a'
#define SDLK_b 'b'
#define SDLK_c 'c'
#define SDLK_d 'd'
#define SDLK_e 'e'
#define SDLK_f 'f'
#define SDLK_g 'g'
#define SDLK_h 'h'
#define SDLK_i 'i'
#define SDLK_j 'j'
#define SDLK_k 'k'
#define SDLK_l 'l'
#define SDLK_m 'm'
#define SDLK_n 'n'
#define SDLK_o 'o'
#define SDLK_p 'p'
#define SDLK_q 'q'
#define SDLK_r 'r'
#define SDLK_s 's'
#define SDLK_t 't'
#define SDLK_u 'u'
#define SDLK_v 'v'
#define SDLK_w 'w'
#define SDLK_x 'x'
#define SDLK_y 'y'
#define SDLK_z 'z'
#define SDLK_CAPSLOCK 0x40000039
#define SDLK_INSERT 0x40000049
#define SDLK_DELETE 0x7f
#define SDLK_UP 0x40000052
#define SDLK_DOWN 0x40000051
#define SDLK_LEFT 0x40000050
#define SDLK_RIGHT 0x4000004f
#define SDLK_ESCAPE 0x1b
#define SDLK_BACKSPACE 0x08
#define SDLK_CLEAR 0x4000009c
#define SDLK_KP_ENTER 0x40000058
#define SDLK_KP_1 0x40000059
#define SDLK_KP_2 0x4000005a
#define SDLK_KP_3 0x4000005b
#define SDLK_KP_4 0x4000005c
#define SDLK_KP_5 0x4000005d
#define SDLK_KP_6 0x4000005e
#define SDLK_KP_7 0x4000005f
#define SDLK_KP_8 0x40000060
#define SDLK_KP_9 0x40000061
#define SDLK_KP_0 0x40000062
#define SDLK_KP_PERIOD 0x40000063
#define SDLK_RSHIFT 0x400000e5
#define SDLK_LCTRL 0x400000e0
#define SDLK_RCTRL 0x400000e4
#define SDLK_LGUI 0x400000e3
#define SDLK_RGUI 0x400000e7
#define SDLK_F12 0x40000045
#define SDLK_SCROLLLOCK 0x40000047
#define SDLK_PAUSE 0x40000048
#define SDLK_NUMLOCKCLEAR 0x40000053

inline void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) {}
inline SDL_AudioStatus SDL_GetAudioStatus() { return (SDL_AudioStatus)0; }
inline void SDL_LockAudioDevice(SDL_AudioDeviceID d) {  }
inline void SDL_UnlockAudioDevice(SDL_AudioDeviceID d) {  }
inline int SDL_LoadWAV(const char* f, SDL_AudioSpec* s, unsigned char** d, unsigned int* l) { return 0; }
inline void SDL_FreeWAV(unsigned char* d) {}
inline int SDL_BuildAudioCVT(SDL_AudioCVT* c, int sf, int sc, int sr, int df, int dc, int dr) { return 0; }
inline int SDL_ConvertAudio(SDL_AudioCVT* c) { return 0; }
inline void SDL_DestroyWindow(SDL_Window* w) { if (w) { if (w->surface_buffer) free(w->surface_buffer); delete w; } }
#define SDL_INIT_VIDEO 1
#define SDL_INIT_AUDIO 2
#define SDL_INIT_TIMER 4
#define SDL_INIT_GAMECONTROLLER 8
#define SDL_INIT_JOYSTICK 16
#define SDL_arraysize(X) (sizeof(X)/sizeof(X[0]))
#define SDL_VERSION_ATLEAST(X, Y, Z) 0
static inline void _SDL_PS3_InitKeyboard();

inline int SDL_Init(int f) {
	static bool pad_init = false;
	if ((f & SDL_INIT_JOYSTICK) && !pad_init) {
		cellPadInit(7);
		pad_init = true;
	}
	_SDL_PS3_InitKeyboard();
	return 0;
}
inline int SDL_InitSubSystem(Uint32 f) { return SDL_Init(f); }
inline void SDL_Quit() {
	cellPadEnd();
	cellKbEnd();
}
inline char* SDL_GetError() { return (char*)""; }
inline int SDL_SetHint(const char* n, const char* v) { return 1; }
inline void SDL_WarpMouseInWindow(SDL_Window* w, int x, int y) {}
inline int SDL_GetModState() { return 0; }
inline int SDL_ShowSimpleMessageBox(uint32 f, const char* t, const char* m, struct SDL_Window* w) { return 0; }
inline int SDL_ShowMessageBox(const struct SDL_MessageBoxData* d, int* b) { if (b) *b = 0; return 0; }

struct _SDL_Joystick { int port; };
struct _SDL_PS3_JoystickData {
	CellPadData data;
	unsigned int last_update_ms;
};
static _SDL_PS3_JoystickData _ps3_joystick_cache[7];
inline bool _SDL_PS3_GetJoystickData(int port, CellPadData* outData) {
	static bool cache_init = false;
	if (!cache_init) {
		for (int i = 0; i < 7; ++i) _ps3_joystick_cache[i].last_update_ms = 0;
		cache_init = true;
	}

	unsigned int now = SDL_GetTicks();

	if (now - _ps3_joystick_cache[port].last_update_ms >= 8 || _ps3_joystick_cache[port].last_update_ms == 0) {
		CellPadData newData;
		if (cellPadGetData(port, &newData) == CELL_OK && newData.len > 0) {
			_ps3_joystick_cache[port].data = newData;
			_ps3_joystick_cache[port].last_update_ms = now;
		}
	}
	*outData = _ps3_joystick_cache[port].data;
	return _ps3_joystick_cache[port].data.len > 0;
}
typedef struct _SDL_Joystick SDL_Joystick;
typedef struct _SDL_GameController SDL_GameController;
typedef enum {
	SDL_CONTROLLER_BINDTYPE_NONE = 0,
	SDL_CONTROLLER_BINDTYPE_AXIS,
	SDL_CONTROLLER_BINDTYPE_BUTTON,
	SDL_CONTROLLER_BINDTYPE_HAT
} SDL_GameControllerBindType;
struct SDL_GameControllerButtonBind {
	SDL_GameControllerBindType bindType;
	union {
		int button;
		int axis;
		struct {
			int hat;
			int hat_mask;
		} hat;
	} value;
};
#define SDL_CONTROLLER_AXIS_LEFTX 0
#define SDL_CONTROLLER_AXIS_LEFTY 1
#define SDL_CONTROLLER_BUTTON_A 0
#define SDL_CONTROLLER_BUTTON_B 1
#define SDL_CONTROLLER_BUTTON_X 2
#define SDL_CONTROLLER_BUTTON_Y 3
#define SDL_CONTROLLER_BUTTON_BACK 4
#define SDL_CONTROLLER_BUTTON_GUIDE 5
#define SDL_CONTROLLER_BUTTON_START 6
#define SDL_CONTROLLER_BUTTON_LEFTSTICK 7
#define SDL_CONTROLLER_BUTTON_RIGHTSTICK 8
#define SDL_CONTROLLER_BUTTON_LEFTSHOULDER 9
#define SDL_CONTROLLER_BUTTON_RIGHTSHOULDER 10
#define SDL_CONTROLLER_BUTTON_DPAD_UP 11
#define SDL_CONTROLLER_BUTTON_DPAD_DOWN 12
#define SDL_CONTROLLER_BUTTON_DPAD_LEFT 13
#define SDL_CONTROLLER_BUTTON_DPAD_RIGHT 14

inline const char* SDL_JoystickName(SDL_Joystick* j) { return "PLAYSTATION(R)3 Controller"; }
inline const char* SDL_GameControllerName(SDL_GameController* c) { return (const char*)0; }
inline SDL_GameControllerButtonBind SDL_GameControllerGetBindForAxis(SDL_GameController* c, int a) { SDL_GameControllerButtonBind b; b.bindType = SDL_CONTROLLER_BINDTYPE_NONE; return b; }
inline SDL_GameControllerButtonBind SDL_GameControllerGetBindForButton(SDL_GameController* c, int bt) { SDL_GameControllerButtonBind b; b.bindType = SDL_CONTROLLER_BINDTYPE_NONE; return b; }
inline int SDL_JoystickNumButtons(SDL_Joystick* j) { return 16; }
inline unsigned char SDL_JoystickGetButton(SDL_Joystick* j, int b) {
	if (!j) return 0;
	CellPadData data;
	if (!_SDL_PS3_GetJoystickData(j->port, &data)) return 0;
	uint16 digital1 = data.button[CELL_PAD_BTN_OFFSET_DIGITAL1];
	uint16 digital2 = data.button[CELL_PAD_BTN_OFFSET_DIGITAL2];
	switch (b) {
	case 0: return (digital2 & CELL_PAD_CTRL_CROSS) ? 1 : 0;
	case 1: return (digital2 & CELL_PAD_CTRL_CIRCLE) ? 1 : 0;
	case 2: return (digital2 & CELL_PAD_CTRL_SQUARE) ? 1 : 0;
	case 3: return (digital2 & CELL_PAD_CTRL_TRIANGLE) ? 1 : 0;
	case 4: return (digital1 & CELL_PAD_CTRL_START) ? 1 : 0;
	case 5: return (digital1 & CELL_PAD_CTRL_SELECT) ? 1 : 0;
	case 6: return (digital2 & CELL_PAD_CTRL_L1) ? 1 : 0;
	case 7: return (digital2 & CELL_PAD_CTRL_R1) ? 1 : 0;
	case 8: return (digital2 & CELL_PAD_CTRL_L2) ? 1 : 0;
	case 9: return (digital2 & CELL_PAD_CTRL_R2) ? 1 : 0;
	case 10: return (digital1 & CELL_PAD_CTRL_L3) ? 1 : 0;
	case 11: return (digital1 & CELL_PAD_CTRL_R3) ? 1 : 0;
	case 12: return (digital1 & CELL_PAD_CTRL_UP) ? 1 : 0;
	case 13: return (digital1 & CELL_PAD_CTRL_DOWN) ? 1 : 0;
	case 14: return (digital1 & CELL_PAD_CTRL_LEFT) ? 1 : 0;
	case 15: return (digital1 & CELL_PAD_CTRL_RIGHT) ? 1 : 0;
	}
	return 0;
}
inline int SDL_JoystickNumAxes(SDL_Joystick* j) { return 4; }
inline short SDL_JoystickGetAxis(SDL_Joystick* j, int a) {
	if (!j) return 0;
	CellPadData data;
	if (!_SDL_PS3_GetJoystickData(j->port, &data)) return 0;
	int ps3_axis = -1;
	switch (a) {
	case 0: ps3_axis = CELL_PAD_BTN_OFFSET_ANALOG_LEFT_X; break;
	case 1: ps3_axis = CELL_PAD_BTN_OFFSET_ANALOG_LEFT_Y; break;
	case 2: ps3_axis = CELL_PAD_BTN_OFFSET_ANALOG_RIGHT_X; break;
	case 3: ps3_axis = CELL_PAD_BTN_OFFSET_ANALOG_RIGHT_Y; break;
	}
	if (ps3_axis != -1) {
		int val = (int)(data.button[ps3_axis] & 0xFF);
		int centered = val - 128;
		if (centered > -50 && centered < 50)
			return 0;
		return (short)(centered * 256);
	}
	return 0;
}
inline int SDL_JoystickNumHats(SDL_Joystick* j) { return 1; }
inline unsigned char SDL_JoystickGetHat(SDL_Joystick* j, int h) {
	if (!j) return 0;
	CellPadData data;
	if (!_SDL_PS3_GetJoystickData(j->port, &data)) return 0;
	uint16 digital1 = data.button[CELL_PAD_BTN_OFFSET_DIGITAL1];
	uint8 hatMask = 0;
	if (digital1 & CELL_PAD_CTRL_UP) hatMask |= 1;
	if (digital1 & CELL_PAD_CTRL_RIGHT) hatMask |= 2;
	if (digital1 & CELL_PAD_CTRL_DOWN) hatMask |= 4;
	if (digital1 & CELL_PAD_CTRL_LEFT) hatMask |= 8;
	return hatMask;
}
inline int SDL_NumJoysticks() {
	CellPadInfo2 info;
	return (cellPadGetInfo2(&info) == CELL_OK) ? info.now_connect : 0;
}
inline SDL_Joystick* SDL_JoystickOpen(int i) {
	CellPadInfo2 info;
	if (cellPadGetInfo2(&info) != CELL_OK) return nullptr;
	int connectedCount = 0;
	for (int port = 0; port < 7; port++) {
		if (info.port_status[port] & CELL_PAD_STATUS_CONNECTED) {
			if (connectedCount == i) {
				SDL_Joystick* j = new SDL_Joystick;
				j->port = port;
				return j;
			}
			connectedCount++;
		}
	}
	return nullptr;
}
inline void SDL_JoystickClose(SDL_Joystick* j) { if (j) delete j; }
inline int SDL_JoystickInstanceID(SDL_Joystick* j) { return j ? j->port : -1; }
inline SDL_GameController* SDL_GameControllerOpen(int i) { return (SDL_GameController*)0; }

inline int SDL_JoystickHasRumble(SDL_Joystick* j) {
	if (!j) return 0;
	CellPadInfo2 info;
	if (cellPadGetInfo2(&info) != CELL_OK) return 0;
	return (info.device_capability[j->port] & CELL_PAD_CAPABILITY_ACTUATOR) ? 1 : 0;
}

struct _SDL_PS3_RumbleState {
	unsigned short low, high;
	unsigned int   acc;
	bool           dirty;
	bool           active;
};
inline _SDL_PS3_RumbleState* _SDL_PS3_RumbleStates() { static _SDL_PS3_RumbleState s[7]; return s; }

inline void _SDL_PS3_FlushRumble() {
	_SDL_PS3_RumbleState* states = _SDL_PS3_RumbleStates();
	for (int p = 0; p < 7; ++p) {
		_SDL_PS3_RumbleState& st = states[p];
		if (!st.active && !st.dirty) continue;

		CellPadActParam act;
		memset(&act, 0, sizeof(act));

		unsigned int acc = st.acc;
		if (st.high > 0) {
			acc += st.high;
			if (acc >= 65535) { acc -= 65535; act.motor[0] = 1; }
		}

		const unsigned int l8 = st.low >> 8;
		if (l8 > 0) {
			const unsigned int MIN_EFFECTIVE = 0x50;
			act.motor[1] = (uint8)(MIN_EFFECTIVE + (l8 * (255 - MIN_EFFECTIVE)) / 255);
		}

		if (cellPadSetActDirect(p, &act) != CELL_PAD_ERROR_EBUSY) {
			st.acc = acc;
			st.dirty = false;
			st.active = (st.low > 0 || st.high > 0);
		}
	}
}

inline int SDL_JoystickRumble(SDL_Joystick* j, unsigned short l, unsigned short h, uint32 d) {
	if (!j || j->port < 0 || j->port >= 7) return -1;
	_SDL_PS3_RumbleState& st = _SDL_PS3_RumbleStates()[j->port];
	st.low = l;
	st.high = h;
	st.dirty = true;
	return 0;
}

typedef int64 SDL_TouchID;
typedef struct SDL_Finger {
	float x;
	float y;
	float pressure;
} SDL_Finger;
inline int SDL_GetNumTouchDevices() { return 0; }
inline SDL_TouchID SDL_GetTouchDevice(int i) { return 0; }
inline int SDL_GetNumTouchFingers(SDL_TouchID t) { return 0; }
inline SDL_Finger* SDL_GetTouchFinger(SDL_TouchID t, int i) { return (SDL_Finger*)0; }


inline SDL_Window* SDL_CreateWindow(const char* t, int x, int y, int w, int h, Uint32 f) {
	SDL_Window* win = new SDL_Window;
	win->w = w; win->h = h;
	win->surface_buffer = nullptr;
	return win;
}
inline int SDL_GetWindowID(SDL_Window* w) { return 1; }
inline int SDL_GetWindowDisplayIndex(SDL_Window* w) { return 0; }
inline void SDL_SetWindowFullscreen(SDL_Window* w, Uint32 f) {}
inline void SDL_SetWindowSize(SDL_Window* w, int w1, int h1) { if (w) { w->w = w1; w->h = h1; } }
inline void SDL_GetWindowSize(SDL_Window* w, int* w1, int* h1) { if (w) { if (w1) *w1 = w->w; if (h1) *h1 = w->h; } else { if (w1) *w1 = 1280; if (h1) *h1 = 720; } }
inline void SDL_SetWindowPosition(SDL_Window* w, int x, int y) {}
inline void SDL_SetWindowResizable(SDL_Window* w, int r) {}
inline void SDL_SetWindowBordered(SDL_Window* w, int b) {}
inline int SDL_ShowCursor(int t) { return 0; }
struct SDL_Rect { int x, y, w, h; };
inline int SDL_GetDisplayBounds(int i, SDL_Rect* r) { if (r) { r->x = r->y = 0; r->w = 1920; r->h = 1080; } return 0; }
struct SDL_DisplayMode { int w, h; };
inline int SDL_GetDesktopDisplayMode(int i, SDL_DisplayMode* m) { if (m) { m->w = 1920; m->h = 1080; } return 0; }
#define SDL_QUIT 1
#define SDL_WINDOWEVENT 2
#define SDL_WINDOWEVENT_RESIZED 3
#define SDL_WINDOWEVENT_SIZE_CHANGED 4
#define SDL_KEYDOWN 5
#define SDL_KEYUP 6
#define SDL_TEXTINPUT 7
#define SDL_MOUSEBUTTONDOWN 8
#define SDL_MOUSEBUTTONUP 9
#define SDL_MOUSEWHEEL 10
#define SDL_MOUSEMOTION 11
#define SDL_JOYDEVICEADDED 12
#define SDL_JOYDEVICEREMOVED 13
#define SDL_APP_WILLENTERBACKGROUND 14

#define SDL_FALSE 0
#define SDL_TRUE 1
#define SDL_PRESSED 1

#ifndef CELL_KB_MAX_KEYCODES
#define CELL_KB_MAX_KEYCODES 62
#endif
#ifndef CELL_KB_CODETYPE_RAW
#define CELL_KB_CODETYPE_RAW 0
#endif
#ifndef CELL_KB_RMODE_PACKET
#define CELL_KB_RMODE_PACKET 1
#endif
#ifndef CELL_KB_MKEY_L_SHIFT
#define CELL_KB_MKEY_L_SHIFT  (1<<1)
#endif
#ifndef CELL_KB_MKEY_R_SHIFT
#define CELL_KB_MKEY_R_SHIFT  (1<<5)
#endif
#ifndef CELL_KB_MKEY_L_CTRL
#define CELL_KB_MKEY_L_CTRL   (1<<0)
#endif
#ifndef CELL_KB_MKEY_R_CTRL
#define CELL_KB_MKEY_R_CTRL   (1<<4)
#endif
#ifndef CELL_KB_MKEY_L_ALT
#define CELL_KB_MKEY_L_ALT    (1<<2)
#endif
#ifndef CELL_KB_MKEY_R_ALT
#define CELL_KB_MKEY_R_ALT    (1<<6)
#endif
#ifndef CELL_KB_MKEY_L_GUI
#define CELL_KB_MKEY_L_GUI    (1<<3)
#endif
#ifndef CELL_KB_MKEY_R_GUI
#define CELL_KB_MKEY_R_GUI    (1<<7)
#endif

#define PS3_KB_MAX 2
struct _SDL_PS3_KbState {
	uint8_t connected;
	CellKbData last_data;
};
static _SDL_PS3_KbState _ps3_kb_connected[PS3_KB_MAX];
static uint8_t _ps3_keyboard_state[256];
static uint32_t _ps3_keyboard_modifiers;
static uint8_t _ps3_kb_initialized = 0;

#define PS3_EV_QUEUE_SIZE 64
static SDL_Event _ps3_ev_queue[PS3_EV_QUEUE_SIZE];
static int _ps3_ev_queue_head = 0;
static int _ps3_ev_queue_tail = 0;

static inline void _ps3_push_event(const SDL_Event& ev) {
	int next = (_ps3_ev_queue_head + 1) % PS3_EV_QUEUE_SIZE;
	if (next != _ps3_ev_queue_tail) {
		_ps3_ev_queue[_ps3_ev_queue_head] = ev;
		_ps3_ev_queue_head = next;
	}
}

static inline bool _ps3_pop_event(SDL_Event* ev) {
	if (_ps3_ev_queue_head == _ps3_ev_queue_tail) return false;
	*ev = _ps3_ev_queue[_ps3_ev_queue_tail];
	_ps3_ev_queue_tail = (_ps3_ev_queue_tail + 1) % PS3_EV_QUEUE_SIZE;
	return true;
}

static inline void _SDL_PS3_InitKeyboard() {
	if (!_ps3_kb_initialized) {
		int ret = cellKbInit(PS3_KB_MAX);
		if (ret == 0) {
			_ps3_kb_initialized = 1;
			memset(_ps3_keyboard_state, 0, sizeof(_ps3_keyboard_state));
			_ps3_keyboard_modifiers = 0;
			memset(_ps3_kb_connected, 0, sizeof(_ps3_kb_connected));
		}
	}
}

static inline int _SDL_PS3_HID_To_Keycode(uint8_t code) {
	if (code >= 0x04 && code <= 0x1D) return SDLK_a + (code - 0x04);
	if (code >= 0x1E && code <= 0x26) return SDLK_1 + (code - 0x1E);
	if (code == 0x27) return SDLK_0;
	if (code >= 0x3A && code <= 0x43) return SDLK_F1 + (code - 0x3A);
	if (code == 0x44) return SDLK_F11;
	if (code == 0x45) return SDLK_F12;

	switch (code) {
	case 0x28: return SDLK_RETURN;
	case 0x29: return SDLK_ESCAPE;
	case 0x2A: return SDLK_BACKSPACE;
	case 0x2B: return SDLK_TAB;
	case 0x2C: return SDLK_SPACE;
	case 0x2D: return SDLK_MINUS;
	case 0x2E: return SDLK_EQUALS;
	case 0x2F: return SDLK_LEFTBRACKET;
	case 0x30: return SDLK_RIGHTBRACKET;
	case 0x31: return SDLK_BACKSLASH;
	case 0x33: return SDLK_SEMICOLON;
	case 0x34: return SDLK_QUOTE;
	case 0x35: return SDLK_BACKQUOTE;
	case 0x36: return SDLK_COMMA;
	case 0x37: return SDLK_PERIOD;
	case 0x38: return SDLK_SLASH;
	case 0x39: return SDLK_CAPSLOCK;
	case 0x46: return SDLK_PRINTSCREEN;
	case 0x47: return SDLK_SCROLLLOCK;
	case 0x48: return SDLK_PAUSE;
	case 0x49: return SDLK_INSERT;
	case 0x4A: return SDLK_HOME;
	case 0x4B: return SDLK_PAGEUP;
	case 0x4C: return SDLK_DELETE;
	case 0x4D: return SDLK_END;
	case 0x4E: return SDLK_PAGEDOWN;
	case 0x4F: return SDLK_RIGHT;
	case 0x50: return SDLK_LEFT;
	case 0x51: return SDLK_DOWN;
	case 0x52: return SDLK_UP;
	case 0x53: return SDLK_NUMLOCKCLEAR;
	case 0x54: return SDLK_KP_DIVIDE;
	case 0x55: return SDLK_KP_MULTIPLY;
	case 0x56: return SDLK_KP_MINUS;
	case 0x57: return SDLK_KP_PLUS;
	case 0x58: return SDLK_KP_ENTER;
	case 0x59: return SDLK_KP_1;
	case 0x5A: return SDLK_KP_2;
	case 0x5B: return SDLK_KP_3;
	case 0x5C: return SDLK_KP_4;
	case 0x5D: return SDLK_KP_5;
	case 0x5E: return SDLK_KP_6;
	case 0x5F: return SDLK_KP_7;
	case 0x60: return SDLK_KP_8;
	case 0x61: return SDLK_KP_9;
	case 0x62: return SDLK_KP_0;
	case 0x63: return SDLK_KP_PERIOD;
	default:   break;
	}
	return 0;
}
static inline int SDL_IsTextInputActive() { return 0; }
static inline void SDL_StartTextInput() {}
static inline void SDL_StopTextInput() {}

static inline int SDL_SetClipboardText(const char*) { return -1; }
static inline char* SDL_GetClipboardText() { return nullptr; }
static inline SDL_bool SDL_HasClipboardText() { return SDL_FALSE; }
static inline void SDL_free(void*) {}

static inline char _SDL_PS3_Get_Text_Char(int key, bool shift_held) {
	if (key >= SDLK_a && key <= SDLK_z) {
		return shift_held ? (char)(key - SDLK_a + 'A') : (char)key;
	}
	if (!shift_held) return (char)key;

	switch (key) {
	case '1': return '!';
	case '2': return '@';
	case '3': return '#';
	case '4': return '$';
	case '5': return '%';
	case '6': return '^';
	case '7': return '&';
	case '8': return '*';
	case '9': return '(';
	case '0': return ')';
	case '-': return '_';
	case '=': return '+';
	case '[': return '{';
	case ']': return '}';
	case '\\': return '|';
	case ';': return ':';
	case '\'': return '"';
	case '`': return '~';
	case ',': return '<';
	case '.': return '>';
	case '/': return '?';
	default:  break;
	}
	return (char)key;
}

static inline int _SDL_PS3_PollKeyboardEvents(SDL_Event* e) {
	if (_ps3_pop_event(e)) return 1;

	if (!_ps3_kb_initialized) {
		_SDL_PS3_InitKeyboard();
		if (!_ps3_kb_initialized) return 0;
	}

	CellKbInfo kbInfo;
	if (cellKbGetInfo(&kbInfo) != 0) return 0;

	uint8_t current_held[256];
	uint32_t current_modifiers = 0;
	memset(current_held, 0, sizeof(current_held));

	for (int i = 0; i < PS3_KB_MAX; i++) {
		if (i < (int)kbInfo.max_connect && kbInfo.status[i] != 0) {
			if (!_ps3_kb_connected[i].connected) {
				cellKbSetCodeType(i, CELL_KB_CODETYPE_RAW);
				cellKbSetReadMode(i, CELL_KB_RMODE_PACKET);
				_ps3_kb_connected[i].connected = 1;
				memset(&_ps3_kb_connected[i].last_data, 0, sizeof(CellKbData));
			}

			int safety = 0;
			CellKbData kbData;
			while (safety < 64) {
				kbData.len = 0xFFFFFFFF;
				kbData.mkey = 0xFFFFFFFF;
				int readRes = cellKbRead(i, &kbData);
				if (readRes == CELL_KB_ERROR_NO_DEVICE || readRes == CELL_KB_ERROR_UNINITIALIZED) {
					memset(&_ps3_kb_connected[i].last_data, 0, sizeof(CellKbData));
					_ps3_kb_connected[i].connected = 0;
					break;
				}
				if (readRes != 0) break;
				if (kbData.len == 0xFFFFFFFF || kbData.mkey == 0xFFFFFFFF) break;

				_ps3_kb_connected[i].last_data = kbData;
				safety++;
			}
		}
		else {
			if (_ps3_kb_connected[i].connected) {
				memset(&_ps3_kb_connected[i].last_data, 0, sizeof(CellKbData));
				_ps3_kb_connected[i].connected = 0;
			}
		}

		if (_ps3_kb_connected[i].connected) {
			int len = _ps3_kb_connected[i].last_data.len;
			if (len > CELL_KB_MAX_KEYCODES) len = CELL_KB_MAX_KEYCODES;
			for (int k = 0; k < len; k++) {
				uint8_t code = _ps3_kb_connected[i].last_data.keycode[k] & 0xFF;
				if (code > 0) current_held[code] = 1;
			}
			if (_ps3_kb_connected[i].last_data.mkey != 0xFFFFFFFF) {
				current_modifiers |= _ps3_kb_connected[i].last_data.mkey;
			}
		}
	}

	for (int i = 0; i < 256; i++) {
		if (current_held[i] && !_ps3_keyboard_state[i]) {
			int sdl_key = _SDL_PS3_HID_To_Keycode((uint8_t)i);
			if (sdl_key != 0) {
				SDL_Event ev;
				memset(&ev, 0, sizeof(ev));
				ev.type = SDL_KEYDOWN;
				ev.key.state = SDL_PRESSED;
				ev.key.keysym.sym = sdl_key;
				ev.key.keysym.scancode = i;
				_ps3_push_event(ev);

				if ((sdl_key >= SDLK_a && sdl_key <= SDLK_z) ||
					(sdl_key >= SDLK_0 && sdl_key <= SDLK_9) ||
					sdl_key == SDLK_SPACE || sdl_key == SDLK_MINUS || sdl_key == SDLK_EQUALS ||
					sdl_key == SDLK_LEFTBRACKET || sdl_key == SDLK_RIGHTBRACKET || sdl_key == SDLK_BACKSLASH ||
					sdl_key == SDLK_SEMICOLON || sdl_key == SDLK_QUOTE || sdl_key == SDLK_BACKQUOTE ||
					sdl_key == SDLK_COMMA || sdl_key == SDLK_PERIOD || sdl_key == SDLK_SLASH) {
					bool shift_held = (current_modifiers & (CELL_KB_MKEY_L_SHIFT | CELL_KB_MKEY_R_SHIFT)) != 0;
					SDL_Event text_ev;
					memset(&text_ev, 0, sizeof(text_ev));
					text_ev.type = SDL_TEXTINPUT;
					text_ev.text.text[0] = _SDL_PS3_Get_Text_Char(sdl_key, shift_held);
					text_ev.text.text[1] = '\0';
					_ps3_push_event(text_ev);
				}
			}
		}
		else if (!current_held[i] && _ps3_keyboard_state[i]) {
			int sdl_key = _SDL_PS3_HID_To_Keycode((uint8_t)i);
			if (sdl_key != 0) {
				SDL_Event ev;
				memset(&ev, 0, sizeof(ev));
				ev.type = SDL_KEYUP;
				ev.key.state = 0;
				ev.key.keysym.sym = sdl_key;
				ev.key.keysym.scancode = i;
				_ps3_push_event(ev);
			}
		}
		_ps3_keyboard_state[i] = current_held[i];
	}

	static const struct { uint32_t mask; int sdl_key; } modifiers_map[8] = {
		{ CELL_KB_MKEY_L_SHIFT, SDLK_LSHIFT },
		{ CELL_KB_MKEY_R_SHIFT, SDLK_RSHIFT },
		{ CELL_KB_MKEY_L_CTRL, SDLK_LCTRL },
		{ CELL_KB_MKEY_R_CTRL, SDLK_RCTRL },
		{ CELL_KB_MKEY_L_ALT, SDLK_LALT },
		{ CELL_KB_MKEY_R_ALT, SDLK_RALT },
		{ CELL_KB_MKEY_L_GUI, SDLK_LGUI },
		{ CELL_KB_MKEY_R_GUI, SDLK_RGUI }
	};

	for (int m = 0; m < 8; m++) {
		uint8_t new_state = (current_modifiers & modifiers_map[m].mask) ? 1 : 0;
		uint8_t old_state = (_ps3_keyboard_modifiers & modifiers_map[m].mask) ? 1 : 0;
		if (new_state != old_state) {
			SDL_Event ev;
			memset(&ev, 0, sizeof(ev));
			ev.type = new_state ? SDL_KEYDOWN : SDL_KEYUP;
			ev.key.state = new_state ? SDL_PRESSED : 0;
			ev.key.keysym.sym = modifiers_map[m].sdl_key;
			_ps3_push_event(ev);
		}
	}
	_ps3_keyboard_modifiers = current_modifiers;

	return _ps3_pop_event(e) ? 1 : 0;
}

inline int SDL_PollEvent(SDL_Event* e) {
	if (_SDL_PS3_PollKeyboardEvents(e))
		return 1;
	return 0;
}
#define SDL_HINT_VIDEO_ALLOW_SCREENSAVER "SDL_VIDEO_ALLOW_SCREENSAVER"
#define SDL_HINT_ACCELEROMETER_AS_JOYSTICK "SDL_ACCELEROMETER_AS_JOYSTICK"
#define SDL_HINT_RENDER_VSYNC "SDL_RENDER_VSYNC"
#define SDL_WINDOWEVENT_FOCUS_LOST 14

#define SDL_PIXELFORMAT_INDEX1LSB 0
#define SDL_PIXELFORMAT_INDEX1MSB 1
#define SDL_PIXELFORMAT_INDEX4LSB 2
#define SDL_PIXELFORMAT_INDEX4MSB 3
#define SDL_PIXELFORMAT_INDEX8 4
#define SDL_PIXELFORMAT_RGB332 5
#define SDL_PIXELFORMAT_RGB444 6
#define SDL_PIXELFORMAT_RGB555 7
#define SDL_PIXELFORMAT_BGR555 8
#define SDL_PIXELFORMAT_ARGB4444 9
#define SDL_PIXELFORMAT_RGBA4444 10
#define SDL_PIXELFORMAT_ABGR4444 11
#define SDL_PIXELFORMAT_BGRA4444 12
#define SDL_PIXELFORMAT_ARGB1555 13
#define SDL_PIXELFORMAT_RGBA5551 14
#define SDL_PIXELFORMAT_ABGR1555 15
#define SDL_PIXELFORMAT_BGRA5551 16
#define SDL_PIXELFORMAT_RGB565 17
#define SDL_PIXELFORMAT_BGR565 18
#define SDL_PIXELFORMAT_RGB24 19
#define SDL_PIXELFORMAT_BGR24 20
#define SDL_PIXELFORMAT_RGB888 21
#define SDL_PIXELFORMAT_RGBX8888 22
#define SDL_PIXELFORMAT_BGR888 23
#define SDL_PIXELFORMAT_BGRX8888 24
#define SDL_PIXELFORMAT_ARGB8888 25
#define SDL_PIXELFORMAT_RGBA8888 26
#define SDL_PIXELFORMAT_ABGR8888 27
#define SDL_PIXELFORMAT_BGRA8888 28
#define SDL_PIXELFORMAT_ARGB2101010 29
#define SDL_PIXELFORMAT_YV12 30
#define SDL_PIXELFORMAT_IYUV 31
#define SDL_PIXELFORMAT_YUY2 32
#define SDL_PIXELFORMAT_UYVY 33
#define SDL_PIXELFORMAT_YVYU 34
#define SDL_PIXELFORMAT_NV12 35
#define SDL_PIXELFORMAT_NV21 36

#define SDL_BUTTON_LEFT 1
#define SDL_BUTTON_RIGHT 2
#define SDL_BUTTON_MIDDLE 3
#define SDL_BUTTON_X1 4
#define SDL_BUTTON_X2 5

#define SDL_MESSAGEBOX_ERROR 0x00000010
#define SDL_MESSAGEBOX_WARNING 0x00000020
#define SDL_MESSAGEBOX_INFORMATION 0x00000040
#define SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT 0x00000001
#define SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT 0x00000002
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x1000
#define SDL_WINDOWPOS_CENTERED_MASK 0x2FFF0000u
#define SDL_WINDOWPOS_CENTERED_DISPLAY(X) (SDL_WINDOWPOS_CENTERED_MASK|(X))

inline void SDL_CloseAudioDevice(SDL_AudioDeviceID d) {}
inline void SDL_DisableScreenSaver() {}
#define SDL_AUDIO_ALLOW_ANY_CHANGE 0
inline SDL_AudioDeviceID SDL_OpenAudioDevice(const char* d, int is, SDL_AudioSpec* des, SDL_AudioSpec* obt, int f) { return 1; }
inline void SDL_Delay(unsigned int ms) { sys_timer_usleep(ms * 1000); }

#ifndef GL_TEXTURE_BUFFER
#define GL_TEXTURE_BUFFER 0x8C2A
#endif
#ifndef GL_R8UI
#define GL_R8UI 0x8232
#endif
#ifndef GL_R16I
#define GL_R16I 0x8233
#endif
#ifndef GL_R16UI
#define GL_R16UI 0x8234
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_FRAMEBUFFER_BINDING
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_VIEWPORT
#define GL_VIEWPORT 0x0BA2
#endif
#ifndef GL_INVALID_FRAMEBUFFER_OPERATION
#define GL_INVALID_FRAMEBUFFER_OPERATION 0x0506
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_MIN
#define GL_MIN 0
#endif
#ifndef GL_MAX
#define GL_MAX 0
#endif
#ifndef GL_DEPTH_COMPONENT16
#define GL_DEPTH_COMPONENT16 0x81A5
#endif

typedef char GLchar;

inline void glGenVertexArrays(GLsizei n, GLuint* a) {}
inline void glDeleteVertexArrays(GLsizei n, const GLuint* a) {}
inline void glBindVertexArray(GLuint a) {}
inline void glTexBuffer(GLenum target, GLenum internalformat, GLuint buffer) {}
inline void glBindFramebuffer(GLenum target, GLuint framebuffer) { glBindFramebufferOES(target, framebuffer); }
inline void glBlendEquation(GLenum mode) {}
inline void glGenRenderbuffers(GLsizei n, GLuint* b) { glGenRenderbuffersOES(n, b); }
inline void glBindRenderbuffer(GLenum t, GLuint b) { glBindRenderbufferOES(t, b); }
inline void glRenderbufferStorage(GLenum t, GLenum i, GLsizei w, GLsizei h) { glRenderbufferStorageOES(t, i, w, h); }
inline void glDeleteRenderbuffers(GLsizei n, const GLuint* b) { glDeleteRenderbuffersOES(n, b); }
inline void glGenFramebuffers(GLsizei n, GLuint* b) { glGenFramebuffersOES(n, b); }
inline GLenum glCheckFramebufferStatus(GLenum t) { return glCheckFramebufferStatusOES(t); }
inline void glDeleteFramebuffers(GLsizei n, const GLuint* b) { glDeleteFramebuffersOES(n, b); }
inline unsigned char glIsRenderbuffer(GLuint b) { return glIsRenderbufferOES(b); }
inline unsigned char glIsFramebuffer(GLuint b) { return glIsFramebufferOES(b); }
inline void glFramebufferTexture2D(GLenum t, GLenum a, GLenum tt, GLuint te, GLint l) { glFramebufferTexture2DOES(t, a, tt, te, l); }
inline void glFramebufferRenderbuffer(GLenum t, GLenum a, GLenum rt, GLuint r) { glFramebufferRenderbufferOES(t, a, rt, r); }
inline void glDeleteProgram(GLuint p) {}
inline void glDeleteShader(GLuint s) {}
inline GLint glGetUniformLocation(GLuint p, const char* n) { return 0; }
inline GLint glGetAttribLocation(GLuint p, const char* n) { return 0; }
inline void glUniform1i(GLint l, GLint v) {}
inline void glUniform2iv(GLint l, GLsizei c, const GLint* v) {}
inline void glUniform3iv(GLint l, GLsizei c, const GLint* v) {}
inline void glUniform4iv(GLint l, GLsizei c, const GLint* v) {}
inline void glUniform1f(GLint l, GLfloat v) {}
inline void glUniform2fv(GLint l, GLsizei c, const GLfloat* v) {}
inline void glUniform3fv(GLint l, GLsizei c, const GLfloat* v) {}
inline void glUniform4fv(GLint l, GLsizei c, const GLfloat* v) {}
inline void glUniformMatrix3fv(GLint l, GLsizei c, unsigned char t, const GLfloat* v) {}
inline void glUniformMatrix4fv(GLint l, GLsizei c, unsigned char t, const GLfloat* v) {}
inline GLuint glCreateShader(GLenum t) { return 0; }
inline void glShaderSource(GLuint s, GLsizei c, const GLchar** st, const GLint* l) {}
inline void glCompileShader(GLuint s) {}
inline void glGetShaderiv(GLuint s, GLenum p, GLint* v) { if (v) *v = 0; }
inline void glGetShaderInfoLog(GLuint s, GLsizei b, GLsizei* l, GLchar* i) {}
inline GLuint glCreateProgram() { return 0; }
inline void glAttachShader(GLuint p, GLuint s) {}
inline void glBindAttribLocation(GLuint p, GLuint i, const GLchar* n) {}
inline void glLinkProgram(GLuint p) {}
inline void glGetProgramiv(GLuint p, GLenum n, GLint* v) { if (v) *v = 0; }
inline void glGetProgramInfoLog(GLuint p, GLsizei b, GLsizei* l, GLchar* i) {}
inline void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) {}
inline void glClearDepth(float d) { glClearDepthf(d); }
inline void glDepthRange(float n, float f) { glDepthRangef(n, f); }
inline void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer) {}
inline void glEnableVertexAttribArray(GLuint index) {}
inline void glDisableVertexAttribArray(GLuint index) {}
inline void glGenerateMipmap(GLenum target) {}

inline void SDL_GL_SwapWindow(SDL_Window* w) {}
#define SDL_WINDOW_OPENGL 0x01
#define SDL_WINDOW_SHOWN 0x02
#define SDL_WINDOW_FULLSCREEN 0x04
#define SDL_WINDOW_RESIZABLE 0x08
#define SDL_WINDOW_BORDERLESS 0x10
#define SDL_WINDOWPOS_CENTERED 0
typedef void* SDL_GLContext;
inline SDL_GLContext SDL_GL_CreateContext(SDL_Window* w) { return 0; }
inline void SDL_GL_SetSwapInterval(int i) {}
inline int SDL_GL_SetAttribute(int a, int v) { return 0; }
#define SDL_GL_RED_SIZE 1
#define SDL_GL_GREEN_SIZE 2
#define SDL_GL_BLUE_SIZE 3
#define SDL_GL_DEPTH_SIZE 4
#define SDL_GL_DOUBLEBUFFER 5
#define SDL_GL_MULTISAMPLESAMPLES 6
#define SDL_GL_CONTEXT_PROFILE_MASK 7
#define SDL_GL_CONTEXT_PROFILE_CORE 8
#define SDL_GL_CONTEXT_MAJOR_VERSION 9
#define SDL_GL_CONTEXT_MINOR_VERSION 10

struct SDL_PixelFormat { uint32 format; };
struct SDL_Surface { int w, h; void* pixels; SDL_PixelFormat* format; };
inline SDL_Surface* SDL_CreateRGBSurfaceFrom(void* p, int w, int h, int d, int s, Uint32 r, Uint32 g, Uint32 b, Uint32 a) {
	SDL_Surface* surf = new SDL_Surface;
	surf->w = w; surf->h = h; surf->pixels = p;
	surf->format = new SDL_PixelFormat;
	surf->format->format = SDL_PIXELFORMAT_ARGB8888;
	return surf;
}
inline SDL_Surface* SDL_GetWindowSurface(SDL_Window* w) {
	if (!w) return nullptr;
	if (!w->surface_buffer) w->surface_buffer = malloc(w->w * w->h * 4);
	return SDL_CreateRGBSurfaceFrom(w->surface_buffer, w->w, w->h, 32, w->w * 4, 0, 0, 0, 0);
}
inline int SDL_LockSurface(SDL_Surface* s) { return 0; }
inline void SDL_UnlockSurface(SDL_Surface* s) {}
inline int SDL_UpdateWindowSurface(SDL_Window* w) { return 0; }
inline void SDL_SetWindowIcon(SDL_Window* w, SDL_Surface* i) {}
inline void SDL_FreeSurface(SDL_Surface* s) { if (s) { delete s->format; delete s; } }

#endif