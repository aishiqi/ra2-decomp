// SPDX-License-Identifier: MIT
// The game window, the presentation of its RGB565 primary surface, its message queue and the
// keyboard and mouse state, on SDL2.

#include "ra2_sdl.h"
#include <math.h>
#include <stdio.h>
#include "media/sdl_media.h"
#include "media/sdl_speed.h"
#include "media/sdl_gpu.h"
#include "media/sdl_zoom.h"
#include "media/sdl_ios_scene.h"
#include <string.h>
#include <deque>
#ifdef __APPLE__
#include <dispatch/dispatch.h>
#include <TargetConditionals.h>
#endif
#include <string>

extern int VideoModeWidth;
extern int VideoModeHeight;

bool RA2_Replay_Key(int key);
bool RA2_Replay_Click(int x, int y);
void RA2_Replay_Draw_Overlay(SDL_Renderer * renderer, int mouse_x, int mouse_y);
void RA2_Draw_Corner_Text(SDL_Renderer * renderer, char const * text, int right, int y, int scale);

extern int RA2_HiDPI_Scale;
extern int RA2_HiDPI_Base_Scale;
extern float RA2_Window_Scale;
extern bool RA2_Native_Fullscreen;
extern int RA2_Fullscreen_Scaling;
// Matches RA2_FULLSCREEN_PIXEL in sdl_hidpi.h.
static int const FULLSCREEN_PIXEL = 1;
bool RA2_Native_Mode(SDL_DisplayMode * mode);
extern int Frame;
void RA2_Pace_Logic(int fps);

// The window's size in points for a game size: RA2_Window_Scale times it, reduced if needed to fit
// the screen's usable area with the title bar, keeping the game's proportions.
// True when RA2_HEADLESS is set: the window stays hidden and focus never pauses the game.
static bool Headless(void)
{
	static int headless = -1;
	if (headless < 0) headless = SDL_getenv("RA2_HEADLESS") != NULL;
	return(headless != 0);
}

static void Window_Size(int width, int height, int * w, int * h)
{
	double scale = RA2_Window_Scale;
	SDL_Rect usable;
	if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && width > 0 && height > 0) {
		double fit_w = (double)usable.w / width;
		double fit_h = (double)(usable.h - 32) / height;
		if (fit_w < scale) scale = fit_w;
		if (fit_h < scale) scale = fit_h;
	}
	*w = (int)(width * scale + 0.5);
	*h = (int)(height * scale + 0.5);
}

bool Live_Cursor_Pos(POINT * point);
static void Script_Mouse(UINT message, Uint32 button, bool down, int x, int y);

namespace {

struct HWND__ MainWindowObject;

SDL_Window * Window = NULL;
SDL_Renderer * Renderer = NULL;
SDL_Texture * Texture = NULL;
int TextureWidth = 0;
int TextureHeight = 0;
int TextureScale = 0;
bool Windowed = true;

// With RA2_INPUT_SCRIPT set, input comes only from that file; the real mouse is ignored.
bool ScriptActive = false;
int ScriptX = 0;
int ScriptY = 0;
Uint32 ScriptButtons = 0;
// Touch input drives the same pointer as the script until a real mouse moves or clicks.
bool TouchActive = false;

bool Virtual_Pointer(void) { return ScriptActive || TouchActive; }

// The screen in game pixels, and the game's own surfaces, which are larger while zoomed out.
int ModeWidth = 800;
int ModeHeight = 600;
int GameWidth = 800;
int GameHeight = 600;
int LayoutWidth = 0;
int LayoutHeight = 0;

void * volatile PrimaryPixels = NULL;
int PrimaryWidth = 0;
int PrimaryHeight = 0;
int PrimaryPitch = 0;
// Pixels per game pixel in the primary on each axis.
int PrimaryScale = 1;
SDL_atomic_t Dirty;
// Set when the primary's pixels may differ from those last converted for the screen.
SDL_atomic_t PixelsChanged;
Uint32 LastPresent = 0;

unsigned char Palette[768];

RA2_WNDPROC Procedure = NULL;
SDL_mutex * QueueLock = NULL;
std::deque<MSG> Queue;
SDL_threadID MainThreadID = 0;
bool Pumping = false;
bool MouseConfined = false;
SDL_Rect ConfineRect;

void Ensure_Queue(void)
{
	if (QueueLock == NULL) {
		QueueLock = SDL_CreateMutex();
	}
}

bool On_Main_Thread(void)
{
	return MainThreadID != 0 && SDL_ThreadID() == MainThreadID;
}

void Socket_Notify(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	RA2_Post_Message(window, message, wparam, lparam);
}

// The last cursor position seen inside the window, in screen pixels, which the game keeps seeing
// while the pointer is outside it; the centre of the screen until the pointer first enters.
static int LastMouseX = -1;
static int LastMouseY = -1;

static void Remembered_Mouse(int * x, int * y)
{
	if (LastMouseX < 0) {
		LastMouseX = ModeWidth / 2;
		LastMouseY = ModeHeight / 2;
	}
	if (LastMouseX >= ModeWidth) LastMouseX = ModeWidth - 1;
	if (LastMouseY >= ModeHeight) LastMouseY = ModeHeight - 1;
	*x = LastMouseX;
	*y = LastMouseY;
}

static bool Pointer_In_Window(int wx, int wy)
{
	if (Window == NULL || SDL_GetMouseFocus() != Window) return false;
	int width = 0, height = 0;
	SDL_GetWindowSize(Window, &width, &height);
	return wx >= 0 && wy >= 0 && wx < width && wy < height;
}

void Window_To_Logical(int wx, int wy, int * x, int * y)
{
	if (Renderer != NULL) {
		float lx, ly;
		SDL_RenderWindowToLogical(Renderer, wx, wy, &lx, &ly);
		wx = (int)lx;
		wy = (int)ly;
	}
	if (wx < 0) wx = 0;
	if (wy < 0) wy = 0;
	if (wx >= ModeWidth) wx = ModeWidth - 1;
	if (wy >= ModeHeight) wy = ModeHeight - 1;
	*x = wx;
	*y = wy;
}

// Mouse events arrive already in screen pixels, since the renderer has a logical size.
static void Event_To_Logical(int ex, int ey, int * x, int * y)
{
	*x = ex < 0 ? 0 : (ex >= ModeWidth ? ModeWidth - 1 : ex);
	*y = ey < 0 ? 0 : (ey >= ModeHeight ? ModeHeight - 1 : ey);
}

// A screen point as the game sees it on its own surfaces.
// A left drag that began on the battlefield, as the game knows it, stays on the battlefield's edge
// when the pointer leaves it, so a release over the sidebar ends the selection box beside it.
static bool FieldDrag = false;

static void To_Game(int sx, int sy, int * x, int * y)
{
	if (FieldDrag) {
		RA2_Zoom_Field_Point(sx, sy, x, y);
		return;
	}
	RA2_Zoom_Screen_To_Canvas(sx, sy, x, y);
}

// Called with each left button change at its screen point, before the point is converted.
static void Left_Button_Posting(bool down, int sx, int sy)
{
	if (down) FieldDrag = RA2_Zoom_In_Field(sx, sy);
}

static void Left_Button_Posted(bool down)
{
	if (!down) FieldDrag = false;
}

static bool Event_In_Window(int ex, int ey)
{
	if (Window == NULL || SDL_GetMouseFocus() != Window) return false;
	return ex >= 0 && ey >= 0 && ex < ModeWidth && ey < ModeHeight;
}

/*
** Virtual-key numbers by SDL scancode, as a US keyboard reports them.
*/
int Scancode_To_VK(SDL_Scancode sc, bool * extended)
{
	*extended = false;
	if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return 'A' + (sc - SDL_SCANCODE_A);
	if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return '1' + (sc - SDL_SCANCODE_1);
	if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return VK_F1 + (sc - SDL_SCANCODE_F1);
	if (sc >= SDL_SCANCODE_KP_1 && sc <= SDL_SCANCODE_KP_9) return VK_NUMPAD1 + (sc - SDL_SCANCODE_KP_1);
	switch (sc) {
		case SDL_SCANCODE_0: return '0';
		case SDL_SCANCODE_RETURN: return VK_RETURN;
		case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
		case SDL_SCANCODE_BACKSPACE: return VK_BACK;
		case SDL_SCANCODE_TAB: return VK_TAB;
		case SDL_SCANCODE_SPACE: return VK_SPACE;
		case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
		case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
		case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
		case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
		case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
		case SDL_SCANCODE_SEMICOLON: return VK_OEM_1;
		case SDL_SCANCODE_APOSTROPHE: return VK_OEM_7;
		case SDL_SCANCODE_GRAVE: return VK_OEM_3;
		case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
		case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
		case SDL_SCANCODE_SLASH: return VK_OEM_2;
		case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
		case SDL_SCANCODE_PRINTSCREEN: *extended = true; return VK_SNAPSHOT;
		case SDL_SCANCODE_SCROLLLOCK: return VK_SCROLL;
		case SDL_SCANCODE_PAUSE: return VK_PAUSE;
		case SDL_SCANCODE_INSERT: *extended = true; return VK_INSERT;
		case SDL_SCANCODE_HOME: *extended = true; return VK_HOME;
		case SDL_SCANCODE_PAGEUP: *extended = true; return VK_PRIOR;
		case SDL_SCANCODE_DELETE: *extended = true; return VK_DELETE;
		case SDL_SCANCODE_END: *extended = true; return VK_END;
		case SDL_SCANCODE_PAGEDOWN: *extended = true; return VK_NEXT;
		case SDL_SCANCODE_RIGHT: *extended = true; return VK_RIGHT;
		case SDL_SCANCODE_LEFT: *extended = true; return VK_LEFT;
		case SDL_SCANCODE_DOWN: *extended = true; return VK_DOWN;
		case SDL_SCANCODE_UP: *extended = true; return VK_UP;
		case SDL_SCANCODE_NUMLOCKCLEAR: *extended = true; return VK_NUMLOCK;
		case SDL_SCANCODE_KP_DIVIDE: *extended = true; return VK_DIVIDE;
		case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY;
		case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT;
		case SDL_SCANCODE_KP_PLUS: return VK_ADD;
		case SDL_SCANCODE_KP_ENTER: *extended = true; return VK_RETURN;
		case SDL_SCANCODE_KP_0: return VK_NUMPAD0;
		case SDL_SCANCODE_KP_PERIOD: return VK_DECIMAL;
		case SDL_SCANCODE_APPLICATION: *extended = true; return VK_APPS;
		case SDL_SCANCODE_LCTRL: return VK_CONTROL;
		case SDL_SCANCODE_RCTRL: *extended = true; return VK_CONTROL;
		case SDL_SCANCODE_LSHIFT: return VK_SHIFT;
		case SDL_SCANCODE_RSHIFT: return VK_SHIFT;
		case SDL_SCANCODE_LALT: return VK_MENU;
		case SDL_SCANCODE_RALT: *extended = true; return VK_MENU;
		case SDL_SCANCODE_LGUI: *extended = true; return VK_LWIN;
		case SDL_SCANCODE_RGUI: *extended = true; return VK_RWIN;
		default: return 0;
	}
}

/*
** Scancodes that hold a virtual key down, for the key-state queries.
*/
bool VK_Down(int vk, Uint8 const * keys)
{
	switch (vk) {
		case VK_SHIFT: return keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
		case VK_CONTROL: return keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
		case VK_MENU: return keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT];
		case VK_LSHIFT: return keys[SDL_SCANCODE_LSHIFT] != 0;
		case VK_RSHIFT: return keys[SDL_SCANCODE_RSHIFT] != 0;
		case VK_LCONTROL: return keys[SDL_SCANCODE_LCTRL] != 0;
		case VK_RCONTROL: return keys[SDL_SCANCODE_RCTRL] != 0;
		case VK_LMENU: return keys[SDL_SCANCODE_LALT] != 0;
		case VK_RMENU: return keys[SDL_SCANCODE_RALT] != 0;
		case VK_RETURN: return keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_KP_ENTER];
	}
	for (int sc = 0; sc < SDL_NUM_SCANCODES; sc++) {
		if (keys[sc]) {
			bool extended;
			if (Scancode_To_VK((SDL_Scancode)sc, &extended) == vk) return true;
		}
	}
	return false;
}

/*
** Set-1 scan codes of the keys, as the keyboard driver reports them in a key message.
*/
int VK_Scan(int vk)
{
	static char const _letters[] = "\x1E\x30\x2E\x20\x12\x21\x22\x23\x17\x24\x25\x26\x32\x31\x18\x19\x10\x13\x1F\x14\x16\x2F\x11\x2D\x15\x2C";
	if (vk >= 'A' && vk <= 'Z') return (unsigned char)_letters[vk - 'A'];
	if (vk >= '1' && vk <= '9') return 0x02 + (vk - '1');
	if (vk >= VK_F1 && vk <= VK_F10) return 0x3B + (vk - VK_F1);
	switch (vk) {
		case '0': return 0x0B;
		case VK_ESCAPE: return 0x01;
		case VK_OEM_MINUS: return 0x0C;
		case VK_OEM_PLUS: return 0x0D;
		case VK_BACK: return 0x0E;
		case VK_TAB: return 0x0F;
		case VK_OEM_4: return 0x1A;
		case VK_OEM_6: return 0x1B;
		case VK_RETURN: return 0x1C;
		case VK_CONTROL: return 0x1D;
		case VK_OEM_1: return 0x27;
		case VK_OEM_7: return 0x28;
		case VK_OEM_3: return 0x29;
		case VK_SHIFT: return 0x2A;
		case VK_OEM_5: return 0x2B;
		case VK_OEM_COMMA: return 0x33;
		case VK_OEM_PERIOD: return 0x34;
		case VK_OEM_2: return 0x35;
		case VK_MULTIPLY: return 0x37;
		case VK_MENU: return 0x38;
		case VK_SPACE: return 0x39;
		case VK_CAPITAL: return 0x3A;
		case VK_NUMLOCK: return 0x45;
		case VK_SCROLL: return 0x46;
		case VK_HOME: case VK_NUMPAD7: return 0x47;
		case VK_UP: case VK_NUMPAD8: return 0x48;
		case VK_PRIOR: case VK_NUMPAD9: return 0x49;
		case VK_SUBTRACT: return 0x4A;
		case VK_LEFT: case VK_NUMPAD4: return 0x4B;
		case VK_NUMPAD5: return 0x4C;
		case VK_RIGHT: case VK_NUMPAD6: return 0x4D;
		case VK_ADD: return 0x4E;
		case VK_END: case VK_NUMPAD1: return 0x4F;
		case VK_DOWN: case VK_NUMPAD2: return 0x50;
		case VK_NEXT: case VK_NUMPAD3: return 0x51;
		case VK_INSERT: case VK_NUMPAD0: return 0x52;
		case VK_DELETE: case VK_DECIMAL: return 0x53;
		case VK_F11: return 0x57;
		case VK_F12: return 0x58;
	}
	return 0;
}

WPARAM Mouse_Key_Flags(void)
{
	Uint32 buttons = Virtual_Pointer() ? ScriptButtons : SDL_GetMouseState(NULL, NULL);
	SDL_Keymod mod = SDL_GetModState();
	WPARAM flags = 0;
	if (buttons & SDL_BUTTON_LMASK) flags |= MK_LBUTTON;
	if (buttons & SDL_BUTTON_RMASK) flags |= MK_RBUTTON;
	if (buttons & SDL_BUTTON_MMASK) flags |= MK_MBUTTON;
	if (mod & KMOD_SHIFT) flags |= MK_SHIFT;
	if (mod & KMOD_CTRL) flags |= MK_CONTROL;
	return flags;
}

void Post_Key(SDL_KeyboardEvent const & key, bool down)
{
	bool extended;
	int vk = Scancode_To_VK(key.keysym.scancode, &extended);
	if (vk == 0) return;

	bool alt = (key.keysym.mod & KMOD_ALT) != 0 || vk == VK_MENU || vk == VK_F10;
	LPARAM lparam = 1 | (VK_Scan(vk) << 16) | (extended ? (1 << 24) : 0);
	if (key.keysym.mod & KMOD_ALT) lparam |= 1 << 29;
	if (down && key.repeat) lparam |= 1 << 30;
	if (!down) lparam |= 3u << 30;
	lparam = (LPARAM)(LONG)(DWORD)lparam;

	UINT message = down ? (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP);
	RA2_Post_Message(&MainWindowObject, message, vk, lparam);

	/*
	** The control characters a key produces, which text input never reports.
	*/
	if (down) {
		int ch = 0;
		if (vk == VK_RETURN) ch = '\r';
		else if (vk == VK_BACK) ch = '\b';
		else if (vk == VK_TAB) ch = '\t';
		else if (vk == VK_ESCAPE) ch = 0x1B;
		else if ((key.keysym.mod & KMOD_CTRL) && !(key.keysym.mod & KMOD_ALT) && vk >= 'A' && vk <= 'Z') ch = vk - 'A' + 1;
		if (ch != 0) {
			RA2_Post_Message(&MainWindowObject, alt ? WM_SYSCHAR : WM_CHAR, ch, lparam);
		}
	}
}

void Post_Text(char const * utf8)
{
	unsigned char const * s = (unsigned char const *)utf8;
	while (*s) {
		unsigned cp;
		int len;
		if (*s < 0x80) { cp = *s; len = 1; }
		else if ((*s & 0xE0) == 0xC0) { cp = *s & 0x1F; len = 2; }
		else if ((*s & 0xF0) == 0xE0) { cp = *s & 0x0F; len = 3; }
		else { cp = *s & 0x07; len = 4; }
		for (int i = 1; i < len; i++) {
			if ((s[i] & 0xC0) != 0x80) { len = i; break; }
			cp = (cp << 6) | (s[i] & 0x3F);
		}
		s += len;
		if (cp >= 0x20 && cp < 0x100 && cp != 0x7F) {
			RA2_Post_Message(&MainWindowObject, WM_CHAR, cp, 1);
		}
	}
}

void Post_Mouse_Button(SDL_MouseButtonEvent const & button, bool down)
{
	UINT message;
	switch (button.button) {
		case SDL_BUTTON_LEFT: message = down ? WM_LBUTTONDOWN : WM_LBUTTONUP; break;
		case SDL_BUTTON_RIGHT: message = down ? WM_RBUTTONDOWN : WM_RBUTTONUP; break;
		case SDL_BUTTON_MIDDLE: message = down ? WM_MBUTTONDOWN : WM_MBUTTONUP; break;
		default: return;
	}
	int x, y;
	Event_To_Logical(button.x, button.y, &x, &y);
	if (button.button == SDL_BUTTON_LEFT) Left_Button_Posting(down, x, y);
	To_Game(x, y, &x, &y);
	RA2_Post_Message(&MainWindowObject, message, Mouse_Key_Flags(), MAKELONG(x, y));
	if (button.button == SDL_BUTTON_LEFT) Left_Button_Posted(down);
}

bool Unfocused = false;

void Post_Activation(bool active)
{
	Unfocused = !active;
	SDL_AtomicSet(&Dirty, 1);
	RA2_Post_Message(&MainWindowObject, WM_ACTIVATE, active ? WA_ACTIVE : WA_INACTIVE, 0);
	RA2_Post_Message(&MainWindowObject, WM_ACTIVATEAPP, active ? 1 : 0, 0);
}

// One finger is the left button, pressed once it moves or is held; two fingers drag and pinch the
// battlefield, and a two-finger tap is a right click. Positions are window points.
enum { TOUCH_IDLE, TOUCH_PENDING, TOUCH_PRESSED, TOUCH_GESTURE };
int TouchState = TOUCH_IDLE;
int TouchCount = 0;
SDL_FingerID TouchIds[2];
float TouchX[2], TouchY[2];
float TouchStartX = 0, TouchStartY = 0;
Uint32 TouchStartTick = 0;
float GestureMidX = 0, GestureMidY = 0, GestureDist = 0, GestureTravel = 0;
Uint32 GestureTick = 0;
int const TOUCH_SLOP = 10;
Uint32 const TOUCH_HOLD_MS = 180;
Uint32 const TWO_FINGER_TAP_MS = 350;

// Screen pixels for a window point, kept off the outermost pixels so a touch never edge-scrolls.
void Touch_Screen(float wx, float wy, int * x, int * y)
{
	Window_To_Logical((int)wx, (int)wy, x, y);
	if (*x < 2) *x = 2;
	if (*y < 2) *y = 2;
	if (*x > ModeWidth - 3) *x = ModeWidth - 3;
	if (*y > ModeHeight - 3) *y = ModeHeight - 3;
}

// Screen pixels per window point.
float Touch_Scale(void)
{
	int ww = 0, wh = 0;
	SDL_GetWindowSize(Window, &ww, &wh);
	if (ww <= 0) return 1.0f;
	int x0, y0, x1, y1;
	Window_To_Logical(0, wh / 2, &x0, &y0);
	Window_To_Logical(ww - 1, wh / 2, &x1, &y1);
	float scale = (float)(x1 - x0) / (float)(ww - 1);
	return scale > 0 ? scale : 1.0f;
}

void Touch_Mouse(UINT message, Uint32 button, bool down, float wx, float wy)
{
	int x, y;
	Touch_Screen(wx, wy, &x, &y);
	Script_Mouse(message, button, down, x, y);
}

void Touch_Press(void)
{
	Touch_Mouse(WM_LBUTTONDOWN, SDL_BUTTON_LMASK, true, TouchStartX, TouchStartY);
	TouchState = TOUCH_PRESSED;
}

void Gesture_Measure(float * mx, float * my, float * dist)
{
	*mx = (TouchX[0] + TouchX[1]) * 0.5f;
	*my = (TouchY[0] + TouchY[1]) * 0.5f;
	*dist = sqrtf((TouchX[0] - TouchX[1]) * (TouchX[0] - TouchX[1]) + (TouchY[0] - TouchY[1]) * (TouchY[0] - TouchY[1]));
}

// With a logical size set, SDL gives a finger's place as a fraction of the renderer's viewport;
// this turns it back into window points.
void Finger_To_Window(SDL_TouchFingerEvent const & finger, float * wx, float * wy)
{
	int lw = 0, lh = 0;
	if (Renderer != NULL) SDL_RenderGetLogicalSize(Renderer, &lw, &lh);
	if (lw <= 0 || lh <= 0) {
		int ww = 0, wh = 0;
		SDL_GetWindowSize(Window, &ww, &wh);
		*wx = finger.x * ww;
		*wy = finger.y * wh;
		return;
	}
	SDL_Rect view;
	SDL_RenderGetViewport(Renderer, &view);
	int x = 0, y = 0;
	SDL_RenderLogicalToWindow(Renderer, finger.x * view.w, finger.y * view.h, &x, &y);
	*wx = (float)x;
	*wy = (float)y;
}

void Touch_Event(SDL_TouchFingerEvent const & finger)
{
	if (Window == NULL || SDL_GetTouchDeviceType(finger.touchId) != SDL_TOUCH_DEVICE_DIRECT) return;
	float wx, wy;
	Finger_To_Window(finger, &wx, &wy);
	int slot = -1;
	for (int i = 0; i < TouchCount; i++) if (TouchIds[i] == finger.fingerId) slot = i;
	TouchActive = true;

	if (finger.type == SDL_FINGERDOWN) {
		if (slot >= 0 || TouchCount >= 2) return;
		TouchIds[TouchCount] = finger.fingerId;
		TouchX[TouchCount] = wx;
		TouchY[TouchCount] = wy;
		TouchCount++;
		if (TouchCount == 1 && TouchState == TOUCH_IDLE) {
			TouchState = TOUCH_PENDING;
			TouchStartX = wx;
			TouchStartY = wy;
			TouchStartTick = SDL_GetTicks();
			Touch_Mouse(WM_MOUSEMOVE, 0, false, wx, wy);
		} else if (TouchCount == 2) {
			if (TouchState == TOUCH_PRESSED) Touch_Mouse(WM_LBUTTONUP, SDL_BUTTON_LMASK, false, TouchX[0], TouchY[0]);
			TouchState = TOUCH_GESTURE;
			Gesture_Measure(&GestureMidX, &GestureMidY, &GestureDist);
			GestureTravel = 0;
			GestureTick = SDL_GetTicks();
		}
		return;
	}
	if (slot < 0) return;

	if (finger.type == SDL_FINGERMOTION) {
		TouchX[slot] = wx;
		TouchY[slot] = wy;
		if (TouchState == TOUCH_PENDING) {
			if (fabsf(wx - TouchStartX) > TOUCH_SLOP || fabsf(wy - TouchStartY) > TOUCH_SLOP) {
				Touch_Press();
				Touch_Mouse(WM_MOUSEMOVE, 0, false, wx, wy);
			}
		} else if (TouchState == TOUCH_PRESSED) {
			Touch_Mouse(WM_MOUSEMOVE, 0, false, wx, wy);
		} else if (TouchState == TOUCH_GESTURE && TouchCount == 2) {
			float mx, my, dist;
			Gesture_Measure(&mx, &my, &dist);
			float scale = Touch_Scale();
			GestureTravel += fabsf(mx - GestureMidX) + fabsf(my - GestureMidY) + fabsf(dist - GestureDist);
			RA2_Zoom_Drag((mx - GestureMidX) * scale, (my - GestureMidY) * scale);
			if (GestureDist > 1.0f && dist > 1.0f) {
				int sx, sy;
				Touch_Screen(mx, my, &sx, &sy);
				RA2_Zoom_Pinch(dist / GestureDist, sx, sy);
			}
			GestureMidX = mx;
			GestureMidY = my;
			GestureDist = dist;
		}
		return;
	}

	// SDL_FINGERUP
	TouchX[slot] = wx;
	TouchY[slot] = wy;
	if (TouchState == TOUCH_PENDING) {
		Touch_Press();
		Touch_Mouse(WM_LBUTTONUP, SDL_BUTTON_LMASK, false, TouchStartX, TouchStartY);
		TouchState = TOUCH_IDLE;
	} else if (TouchState == TOUCH_PRESSED) {
		Touch_Mouse(WM_LBUTTONUP, SDL_BUTTON_LMASK, false, wx, wy);
		TouchState = TOUCH_IDLE;
	} else if (TouchState == TOUCH_GESTURE && TouchCount == 2 && GestureTravel < 2 * TOUCH_SLOP && SDL_GetTicks() - GestureTick < TWO_FINGER_TAP_MS) {
		Touch_Mouse(WM_RBUTTONDOWN, SDL_BUTTON_RMASK, true, GestureMidX, GestureMidY);
		Touch_Mouse(WM_RBUTTONUP, SDL_BUTTON_RMASK, false, GestureMidX, GestureMidY);
		GestureTravel = 1e9f;
	}
	TouchIds[slot] = TouchIds[TouchCount - 1];
	TouchX[slot] = TouchX[TouchCount - 1];
	TouchY[slot] = TouchY[TouchCount - 1];
	TouchCount--;
	if (TouchCount == 0) TouchState = TOUCH_IDLE;
}

// A finger held still long enough becomes a press, so it can drag a selection box.
void Touch_Update(void)
{
	if (TouchState == TOUCH_PENDING && SDL_GetTicks() - TouchStartTick >= TOUCH_HOLD_MS) Touch_Press();
}

void Translate_Event(SDL_Event const & event)
{
	switch (event.type) {
		case SDL_QUIT:
			RA2_Post_Message(&MainWindowObject, WM_SYSCOMMAND, SC_CLOSE, 0);
			break;

		case SDL_KEYDOWN:
#if TARGET_OS_IOS
			if (!SDL_IsTextInputActive()) SDL_StartTextInput();
#endif
			if (RA2_Replay_Key(event.key.keysym.sym)) break;
			Post_Key(event.key, true);
			break;

		case SDL_KEYUP:
			Post_Key(event.key, false);
			break;

		case SDL_TEXTINPUT:
			Post_Text(event.text.text);
			break;

		case SDL_MOUSEMOTION: {
			if (event.motion.which == SDL_TOUCH_MOUSEID) break;
			if (TouchActive && !ScriptActive) {
				// A mouse taking over from touch starts where the touch pointer was.
				TouchActive = false;
				int wx = ScriptX, wy = ScriptY;
				if (Renderer != NULL) SDL_RenderLogicalToWindow(Renderer, (float)ScriptX, (float)ScriptY, &wx, &wy);
				SDL_WarpMouseInWindow(Window, wx, wy);
				break;
			}
			TouchActive = false;
			if (ScriptActive) break;
			int x, y;
			if (Event_In_Window(event.motion.x, event.motion.y)) {
				Event_To_Logical(event.motion.x, event.motion.y, &x, &y);
				LastMouseX = x;
				LastMouseY = y;
			} else {
				Remembered_Mouse(&x, &y);
			}
			To_Game(x, y, &x, &y);
			RA2_Post_Message(&MainWindowObject, WM_MOUSEMOVE, Mouse_Key_Flags(), MAKELONG(x, y));
			break;
		}

		case SDL_MOUSEBUTTONDOWN: {
			if (event.button.which == SDL_TOUCH_MOUSEID) break;
			TouchActive = false;
			if (ScriptActive) break;
			int x, y;
			Event_To_Logical(event.button.x, event.button.y, &x, &y);
			if (event.button.button == SDL_BUTTON_LEFT && RA2_Zoom_Click(x, y, true)) break;
			To_Game(x, y, &x, &y);
			if (event.button.button == SDL_BUTTON_LEFT && RA2_Replay_Click(x, y)) break;
			Post_Mouse_Button(event.button, true);
		}
			break;

		case SDL_MOUSEBUTTONUP: {
			if (event.button.which == SDL_TOUCH_MOUSEID) break;
			TouchActive = false;
			if (ScriptActive) break;
			int x, y;
			Event_To_Logical(event.button.x, event.button.y, &x, &y);
			if (event.button.button == SDL_BUTTON_LEFT && RA2_Zoom_Click(x, y, false)) break;
			Post_Mouse_Button(event.button, false);
		}
			break;

		case SDL_FINGERDOWN:
		case SDL_FINGERMOTION:
		case SDL_FINGERUP:
			Touch_Event(event.tfinger);
			break;

		case SDL_MOUSEWHEEL: {
			int delta = event.wheel.y;
			if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) delta = -delta;
			// Command and the wheel zoom the battlefield instead of reaching the game.
			if (SDL_GetModState() & KMOD_GUI) {
				float steps = event.wheel.preciseY;
				if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) steps = -steps;
				int sx, sy;
				Remembered_Mouse(&sx, &sy);
				if (RA2_Zoom_Wheel(steps, sx, sy)) break;
			}
			if (delta != 0) {
				POINT pt;
				Live_Cursor_Pos(&pt);
				WPARAM wparam = (WPARAM)(DWORD)MAKELONG(Mouse_Key_Flags(), (WORD)(short)(delta * WHEEL_DELTA));
				RA2_Post_Message(&MainWindowObject, WM_MOUSEWHEEL, wparam, MAKELONG(pt.x, pt.y));
			}
			break;
		}

		case SDL_WINDOWEVENT:
			switch (event.window.event) {
				case SDL_WINDOWEVENT_FOCUS_GAINED:
					Post_Activation(true);
					break;
				case SDL_WINDOWEVENT_FOCUS_LOST:
					// With the inspector attached the game keeps running while another window has focus.
					if (SDL_getenv("RA2_INSPECT") == NULL && !Headless()) Post_Activation(false);
					break;
				case SDL_WINDOWEVENT_EXPOSED:
					SDL_AtomicSet(&Dirty, 1);
					RA2_Post_Message(&MainWindowObject, WM_PAINT, 0, 0);
					break;
				case SDL_WINDOWEVENT_MOVED:
					RA2_Post_Message(&MainWindowObject, WM_MOVE, 0, 0);
					break;
				case SDL_WINDOWEVENT_MINIMIZED:
					RA2_Post_Message(&MainWindowObject, WM_SYSCOMMAND, SC_MINIMIZE, 0);
					break;
				case SDL_WINDOWEVENT_RESTORED:
					RA2_Post_Message(&MainWindowObject, WM_SYSCOMMAND, SC_RESTORE, 0);
					break;
				case SDL_WINDOWEVENT_CLOSE:
					RA2_Post_Message(&MainWindowObject, WM_SYSCOMMAND, SC_CLOSE, 0);
					break;
			}
			break;
	}
}

bool Message_Matches(MSG const & msg, HWND window, UINT filter_min, UINT filter_max)
{
	if (window != NULL && msg.hwnd != window) return false;
	if (filter_min == 0 && filter_max == 0) return true;
	return msg.message >= filter_min && msg.message <= filter_max;
}

void Update_Confinement(void)
{
	if (Window == NULL) return;
	if (MouseConfined) {
		SDL_SetWindowMouseRect(Window, &ConfineRect);
	} else {
		SDL_SetWindowMouseRect(Window, NULL);
	}
}

bool Fullscreen_Pixel(void)
{
	return !Windowed && RA2_Fullscreen_Scaling == FULLSCREEN_PIXEL;
}

// Maps the game's width x height onto the window. Pixel-to-pixel fullscreen makes the logical
// space the output divided by the scale and centres the game in it, one texel per screen pixel.
void Apply_Layout(int width, int height)
{
	if (Renderer == NULL || width <= 0 || height <= 0) return;
	if (Fullscreen_Pixel()) {
		int output_w = 0, output_h = 0;
		SDL_GetRendererOutputSize(Renderer, &output_w, &output_h);
		int scale = RA2_HiDPI_Base_Scale;
		int logical_w = output_w / scale, logical_h = output_h / scale;
		if (logical_w <= 0 || logical_h <= 0) { logical_w = width; logical_h = height; }
		int current_w = 0, current_h = 0;
		SDL_RenderGetLogicalSize(Renderer, &current_w, &current_h);
		if (current_w != logical_w || current_h != logical_h || !SDL_RenderGetIntegerScale(Renderer)) {
			SDL_RenderSetIntegerScale(Renderer, SDL_TRUE);
			SDL_RenderSetLogicalSize(Renderer, logical_w, logical_h);
		}
		SDL_Rect game = { (logical_w - width) / 2, (logical_h - height) / 2, width, height };
		SDL_RenderSetViewport(Renderer, &game);
	} else {
		SDL_RenderSetIntegerScale(Renderer, SDL_FALSE);
		SDL_RenderSetLogicalSize(Renderer, width, height);
	}
}

}

/*
** Window.
*/
HWND RA2_Window_Create(char const * title, int width, int height, bool windowed)
{
	if (MainThreadID == 0) MainThreadID = SDL_ThreadID();
	Ensure_Queue();
	if (!SDL_WasInit(SDL_INIT_VIDEO)) {
		SDL_InitSubSystem(SDL_INIT_VIDEO);
	}
	if (width > 0 && height > 0) {
		ModeWidth = width;
		GameWidth = width;
		GameHeight = height;
		ModeHeight = height;
	}
	Windowed = windowed;

	bool native = !windowed && RA2_Native_Fullscreen;
	Uint32 flags = SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE;
	if (!windowed && !native) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	// RA2_HEADLESS draws into a window that is never shown, for scripted tests and frame dumps.
	if (Headless()) flags = (flags & ~SDL_WINDOW_FULLSCREEN_DESKTOP) | SDL_WINDOW_HIDDEN;
	bool nearest = windowed ? RA2_Window_Scale != 1.0f : RA2_Fullscreen_Scaling == FULLSCREEN_PIXEL;
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, nearest ? "nearest" : "linear");
	SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
	Window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1, 1, flags);
	if (Window != NULL) {
		int w, h;
		Window_Size(ModeWidth, ModeHeight, &w, &h);
		SDL_SetWindowSize(Window, w, h);
		SDL_SetWindowPosition(Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	}
	if (Window != NULL && native && !Headless()) {
		SDL_DisplayMode mode;
		if (RA2_Native_Mode(&mode)) SDL_SetWindowDisplayMode(Window, &mode);
		if (SDL_SetWindowFullscreen(Window, SDL_WINDOW_FULLSCREEN) != 0) {
			fprintf(stderr, "[video] native fullscreen failed: %s\n", SDL_GetError());
			SDL_SetWindowFullscreen(Window, SDL_WINDOW_FULLSCREEN_DESKTOP);
		}
	}
	if (Window == NULL) return NULL;
#if TARGET_OS_IOS
	RA2_iOS_Attach_Window(Window);
	// An iPhone reports a connected mouse only as movements, which SDL adds up into a position.
	if (!SDL_IsTablet()) SDL_SetRelativeMouseMode(SDL_TRUE);
	// The pointer starts as the touch pointer in the centre, away from the scrolling edges.
	TouchActive = true;
	ScriptX = ModeWidth / 2;
	ScriptY = ModeHeight / 2;
#endif
	Renderer = SDL_CreateRenderer(Window, -1, SDL_RENDERER_ACCELERATED);
	if (Renderer == NULL) Renderer = SDL_CreateRenderer(Window, -1, SDL_RENDERER_SOFTWARE);
	if (Renderer != NULL) {
		RA2_Gpu_Fetch_Ahead(Renderer);
		Apply_Layout(ModeWidth, ModeHeight);
		if (!windowed) {
			int output_w = 0, output_h = 0;
			SDL_DisplayMode current;
			SDL_GetRendererOutputSize(Renderer, &output_w, &output_h);
			if (SDL_GetWindowDisplayMode(Window, &current) == 0) {
				fprintf(stderr, "[video] fullscreen %dx%d @%d Hz, drawing %dx%d pixels\n", current.w, current.h, current.refresh_rate, output_w, output_h);
			}
		}
		SDL_SetRenderDrawColor(Renderer, 0, 0, 0, 255);
		SDL_RenderClear(Renderer);
		SDL_RenderPresent(Renderer);
	}
	SDL_ShowCursor(SDL_DISABLE);
#if TARGET_OS_IOS
	// Text input would raise the on-screen keyboard; it starts with the first hardware key instead.
	SDL_StopTextInput();
#else
	SDL_StartTextInput();
#endif

	RA2_Set_Socket_Notify(Socket_Notify);

	if (Procedure != NULL) {
		Procedure(&MainWindowObject, WM_CREATE, 0, 0);
	}
	if (!Headless()) SDL_RaiseWindow(Window);
	Post_Activation(true);
	RA2_Post_Message(&MainWindowObject, WM_PAINT, 0, 0);
	return &MainWindowObject;
}

void RA2_Window_Destroy(HWND window)
{
	if (window != &MainWindowObject || Window == NULL) return;
	if (Procedure != NULL) {
		Procedure(&MainWindowObject, WM_DESTROY, 0, 0);
	}
	if (Texture != NULL) SDL_DestroyTexture(Texture);
	if (Renderer != NULL) SDL_DestroyRenderer(Renderer);
	SDL_DestroyWindow(Window);
	Texture = NULL;
	Renderer = NULL;
	Window = NULL;
	TextureWidth = TextureHeight = 0;
}

HWND RA2_Window_Handle(void)
{
	return Window != NULL ? &MainWindowObject : NULL;
}

void RA2_Window_Set_Title(char const * title)
{
	if (Window != NULL) SDL_SetWindowTitle(Window, title);
}

std::string RA2_Window_Get_Title(void)
{
	return Window != NULL ? SDL_GetWindowTitle(Window) : "";
}

void RA2_Window_Show_Cursor(bool)
{
	// The port draws the menus' pointer itself.
	SDL_AtomicSet(&Dirty, 1);
	SDL_ShowCursor(SDL_DISABLE);
}

void RA2_Window_Client_Rect(RECT * rect)
{
	rect->left = 0;
	rect->top = 0;
	rect->right = GameWidth;
	rect->bottom = GameHeight;
}

void RA2_Window_Raise(void)
{
	if (Window != NULL && !Headless()) {
		SDL_RestoreWindow(Window);
		SDL_RaiseWindow(Window);
	}
}

/*
** Presentation.
*/
// RGB565 to ARGB8888 for every pixel value, with each channel's low bits copied from its high bits.
static Uint32 Hicolor_To_Argb[65536];

struct Convert_Job {
	unsigned char const * Source;
	int SourcePitch;
	unsigned char * Dest;
	int DestPitch;
	int Width;
	int Height;
	int Bands;
};

static void Convert_Band(void * context, size_t band)
{
	Convert_Job const * job = (Convert_Job const *)context;
	int first = (int)(job->Height * band / job->Bands);
	int last = (int)(job->Height * (band + 1) / job->Bands);
	for (int y = first; y < last; y++) {
		unsigned short const * in = (unsigned short const *)(job->Source + (size_t)y * job->SourcePitch);
		Uint32 * out = (Uint32 *)(job->Dest + (size_t)y * job->DestPitch);
		for (int x = 0; x < job->Width; x++) out[x] = Hicolor_To_Argb[in[x]];
	}
}

static void Convert_Primary(void const * pixels, int pitch, void * dest, int dest_pitch, int width, int height)
{
	static bool ready = false;
	if (!ready) {
		for (int i = 0; i < 65536; i++) {
			Uint32 r = (i >> 11) & 31, g = (i >> 5) & 63, b = i & 31;
			Hicolor_To_Argb[i] = 0xFF000000u | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
		}
		ready = true;
	}
	Convert_Job job = { (unsigned char const *)pixels, pitch, (unsigned char *)dest, dest_pitch, width, height, 8 };
#ifdef __APPLE__
	dispatch_apply_f(job.Bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), &job, Convert_Band);
#else
	for (int band = 0; band < job.Bands; band++) Convert_Band(&job, band);
#endif
}

bool RA2_Video_Set_Mode(int width, int height, int bits_per_pixel)
{
	if (width <= 0 || height <= 0) return false;
	if (bits_per_pixel != 8 && bits_per_pixel != 16) return false;
	// The zoom's own mode changes keep the window and layout as the screen has them.
	if (RA2_Zoom_Changing_Mode()) return true;
	ModeWidth = width;
	ModeHeight = height;
	GameWidth = width;
	GameHeight = height;
	if (Window != NULL) {
		if (Windowed) { int w, h; Window_Size(width, height, &w, &h); SDL_SetWindowSize(Window, w, h); }
		Apply_Layout(width, height);
	}
	Update_Confinement();
	return true;
}

void RA2_Video_Reset_Mode(void)
{
}

void RA2_Video_Set_Primary(void * pixels, int width, int height, int pitch)
{
	if (pixels != PrimaryPixels) RA2_Gpu_Forget_Primary();
	PrimaryPixels = pixels;
	PrimaryWidth = width;
	PrimaryHeight = height;
	PrimaryPitch = pitch;
	if (width > 0 && height > 0) {
		PrimaryScale = RA2_HiDPI_Scale;
		GameWidth = width / PrimaryScale;
		GameHeight = height / PrimaryScale;
		RA2_Zoom_Primary(GameWidth, GameHeight);
		if (!RA2_Zoom_Active()) {
			ModeWidth = GameWidth;
			ModeHeight = GameHeight;
		}
	}
	SDL_AtomicSet(&PixelsChanged, 1);
	SDL_AtomicSet(&Dirty, 1);
}

// While the game is drawing whole frames, the window updates once per frame instead of per screen write.
static Uint32 LastGameFrame = 0;

static bool Frames_Running(void)
{
	return LastGameFrame != 0 && SDL_GetTicks() - LastGameFrame < 100;
}

void RA2_Video_Mark_Dirty(void)
{
	SDL_AtomicSet(&PixelsChanged, 1);
	SDL_AtomicSet(&Dirty, 1);
	if (On_Main_Thread() && !Pumping && !Frames_Running() && SDL_GetTicks() - LastPresent >= 4) {
		RA2_Video_Present();
	}
}

// With RA2_DUMP_FRAME set, writes the presented frame to that BMP path about once a second.
static char const * DumpRequest = NULL;

static void Dump_Frame(void * pixels)
{
	static Uint32 last = 0;
	char const * path = DumpRequest;
	DumpRequest = NULL;
	if (path == NULL) {
		path = SDL_getenv("RA2_DUMP_FRAME");
		if (path == NULL || SDL_GetTicks() - last < 1000) return;
		last = SDL_GetTicks();
	}
	(void)pixels;
	int width = 0, height = 0;
	if (SDL_GetRendererOutputSize(Renderer, &width, &height) != 0) return;
	SDL_Surface * surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
	if (surface == NULL) return;
	if (SDL_RenderReadPixels(Renderer, NULL, SDL_PIXELFORMAT_ARGB8888, surface->pixels, surface->pitch) == 0) {
		SDL_SaveBMP(surface, path);
	}
	SDL_FreeSurface(surface);
}

// Frames the game finished drawing, counted where it copies its composite surface to the screen.
static int Game_Frames = 0;
static int Shown_Fps = 0;
static int Shown_Frames = 0;

// Game frames are shown just under the display's refresh rate: at it Metal stalls the game until
// the window server frees a picture. A frame not shown stays dirty for a later present.
static bool Present_Due(bool take = true, bool ready = true)
{
	static Uint64 last = 0, checked = 0;
	static double credit = 1.0;
	static int refresh = 0;
	Uint64 now = SDL_GetPerformanceCounter();
	Uint64 frequency = SDL_GetPerformanceFrequency();
	if (Window != NULL && (checked == 0 || now - checked > frequency)) {
		SDL_DisplayMode mode;
		int display = SDL_GetWindowDisplayIndex(Window);
		refresh = (display >= 0 && SDL_GetCurrentDisplayMode(display, &mode) == 0) ? mode.refresh_rate : 0;
		checked = now;
	}
	if (RA2_iOS_Refresh_Rate() > 0) refresh = RA2_iOS_Refresh_Rate();
	double elapsed = last != 0 ? (double)(now - last) / frequency : 1.0;
	last = now;
	if (refresh <= 0) return !ready || RA2_Gpu_Present_Ready();
	credit += elapsed * refresh * 0.95;
	if (credit > 1.5) credit = 1.5;
	if (credit < 1.0 || (ready && !RA2_Gpu_Present_Ready())) return false;
	if (take) credit -= 1.0;
	return true;
}

// Whether a frame drawn now would be shown, given the drawing time for the GPU to become free.
// One is always drawn after a pause, and every one at unlimited speed.
bool RA2_Video_Wants_Frame(void)
{
	static Uint64 last = 0;
	if (Renderer == NULL || !On_Main_Thread() || Pumping || RA2_Speed_Is_Unlimited()) return true;
	Uint64 now = SDL_GetPerformanceCounter();
	if (last != 0 && now - last < SDL_GetPerformanceFrequency() / 30 && !Present_Due(false, false)) return false;
	last = now;
	return true;
}

void RA2_Video_Game_Frame(void)
{
	Game_Frames++;
	SDL_AtomicSet(&PixelsChanged, 1);
	RA2_Zoom_Frame_Drawn();
	LastGameFrame = SDL_GetTicks();
	if (LastGameFrame == 0) LastGameFrame = 1;
	if (!On_Main_Thread() || Pumping) return;
	if (Present_Due()) {
		RA2_Video_Present();
	} else {
		SDL_AtomicSet(&Dirty, 1);
	}
}

// The game logic rate given by --fps=N, or 0 to leave the game speed as set.
static int Target_Fps = 0;

int RA2_Video_Target_Fps(void)
{
	return Target_Fps;
}

// With --cursor_high_refresh the port draws the cursor and the selection box over the last game
// frame and shows them at the display's refresh rate, between the game's frames too.
static bool Cursor_High_Refresh = false;
static int Presented_Mouse_X = -1, Presented_Mouse_Y = -1;

// With --gpu, the default on iPhone and iPad, the primary goes to the GPU as RGB565 and a shader
// converts and scales it.
static bool Use_Gpu = false;

bool RA2_Video_Fps_Argument(char const * arg)
{
	if (strcmp(arg, "--gpu") == 0 || strcmp(arg, "--no-gpu") == 0) {
		Use_Gpu = arg[2] == 'g';
		return true;
	}
	if (strcmp(arg, "--cursor_high_refresh") == 0) {
		Cursor_High_Refresh = true;
		fprintf(stderr, "[video] cursor drawn at the display's refresh rate\n");
		return true;
	}
	if (strncmp(arg, "--fps=", 6) != 0) return false;
	int fps = atoi(arg + 6);
	Target_Fps = fps < 0 ? 0 : fps;
	if (Target_Fps > 0) fprintf(stderr, "[fps] target %d logic frames a second\n", Target_Fps);
	return true;
}

// Updates the on-screen logic frame rate every half second; with RA2_FPS set, also logs game frames and
// window presents per second every five seconds.
static void Count_Frame(void)
{
	static Uint32 start = 0;
	static int counted = 0;
	static int enabled = -1;
	static Uint32 log_start = 0;
	static int log_frames = 0;
	static int log_presents = 0;
	if (Target_Fps > 0) RA2_Pace_Logic(Target_Fps);
	Uint32 now = SDL_GetTicks();
	if (enabled < 0) enabled = SDL_getenv("RA2_FPS") != NULL;
	if (start == 0) start = log_start = now;
	if (!RA2_Runs_Unfocused()) log_presents++;
	if (now - start >= 500) {
		static int logic = 0;
		Shown_Fps = (int)((Frame - logic) * 1000.0 / (now - start) + 0.5);
		logic = Frame;
		log_frames += Game_Frames - counted;
		counted = Game_Frames;
		start = now;
	}
	if (enabled && now - log_start >= 5000) {
		static int log_logic = 0;
		fprintf(stderr, "[fps] %.1f (%.1f presents, %.1f logic frames)\n", log_frames * 1000.0 / (now - log_start),
			log_presents * 1000.0 / (now - log_start), (Frame - log_logic) * 1000.0 / (now - log_start));
		log_logic = Frame;
		log_start = now;
		log_frames = 0;
		log_presents = 0;
	}
}

bool RA2_Runs_Unfocused(void)
{
#if TARGET_OS_IOS
	return false;
#else
	return Unfocused;
#endif
}

void RA2_Video_Present(void)
{
	if (Renderer == NULL || !On_Main_Thread()) return;
	if (RA2_Runs_Unfocused()) {
		LastPresent = SDL_GetTicks();
		Count_Frame();
		return;
	}
	SDL_AtomicSet(&Dirty, 0);
	LastPresent = SDL_GetTicks();
	Count_Frame();
	RA2_Zoom_Step_Scroll();

	// Overlays leave their own draw colour behind; the area around the game is always black.
	SDL_SetRenderDrawColor(Renderer, 0, 0, 0, 255);
	SDL_RenderClear(Renderer);
	void * pixels = PrimaryPixels;
	if (pixels != NULL && PrimaryWidth > 0 && PrimaryHeight > 0) {
		// A windowed game keeps its first primary and draws only the visible mode's top-left part;
		// the primary holds PrimaryScale pixels per game pixel on each axis.
		int scale = PrimaryScale;
		int game_width = PrimaryWidth / scale;
		int game_height = PrimaryHeight / scale;
		int width = (VideoModeWidth > 0 && VideoModeWidth < game_width) ? VideoModeWidth : game_width;
		int height = (VideoModeHeight > 0 && VideoModeHeight < game_height) ? VideoModeHeight : game_height;
		// While zoomed the screen keeps its size and shows parts of the game's larger surfaces.
		bool zoomed = RA2_Zoom_Active();
		int shown_width = zoomed ? RA2_Zoom_Screen_Width() : width;
		int shown_height = zoomed ? RA2_Zoom_Screen_Height() : height;
		if ((Texture == NULL && !Use_Gpu) || TextureWidth != width || TextureHeight != height || TextureScale != scale) {
			if (Texture != NULL) SDL_DestroyTexture(Texture);
			Texture = NULL;
			if (!Use_Gpu) Texture = SDL_CreateTexture(Renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width * scale, height * scale);
			if (Texture != NULL && Fullscreen_Pixel()) SDL_SetTextureScaleMode(Texture, SDL_ScaleModeNearest);
			TextureWidth = width;
			TextureHeight = height;
			TextureScale = scale;
			SDL_AtomicSet(&PixelsChanged, 1);
		}
		if (LayoutWidth != shown_width || LayoutHeight != shown_height) {
			LayoutWidth = shown_width;
			LayoutHeight = shown_height;
			Apply_Layout(shown_width, shown_height);
			// A touch pointer left outside a smaller screen returns to its centre.
			if (TouchActive && !ScriptActive && (ScriptX >= shown_width || ScriptY >= shown_height)) {
				ScriptX = shown_width / 2;
				ScriptY = shown_height / 2;
			}
			if (Windowed && Window != NULL) {
				int w, h;
				Window_Size(shown_width, shown_height, &w, &h);
				int current_w = 0, current_h = 0;
				SDL_GetWindowSize(Window, &current_w, &current_h);
				if (current_w != w || current_h != h) {
					SDL_SetWindowSize(Window, w, h);
					SDL_SetWindowPosition(Window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
				}
			}
			ModeWidth = shown_width;
			ModeHeight = shown_height;
			Update_Confinement();
		}
		if (Fullscreen_Pixel()) Apply_Layout(shown_width, shown_height);

		RA2_Zoom_Region regions[4];
		int count = 0;
		if (zoomed) count = RA2_Zoom_Regions(regions, 4);
		if (count == 0) {
			RA2_Zoom_Region whole = { 0, 0, (float)width, (float)height, 0, 0, (float)width, (float)height, false };
			regions[count++] = whole;
		}
		bool drawn = false;
		if (Use_Gpu) {
			RA2_Gpu_Quad quads[4];
			for (int i = 0; i < count; i++) {
				RA2_Zoom_Region const & r = regions[i];
				RA2_Gpu_Quad q = { r.CanvasX * scale, r.CanvasY * scale, r.CanvasW * scale, r.CanvasH * scale,
					r.ScreenX, r.ScreenY, r.ScreenW, r.ScreenH, r.Scaled };
				quads[i] = q;
			}
			bool nearest = Windowed ? RA2_Window_Scale != 1.0f : RA2_Fullscreen_Scaling == FULLSCREEN_PIXEL;
			drawn = RA2_Gpu_Draw(Renderer, pixels, PrimaryPitch, PrimaryHeight, width * scale, height * scale, quads, count, nearest);
			if (!drawn) Use_Gpu = false;
		}
		if (!drawn && Texture == NULL) {
			Texture = SDL_CreateTexture(Renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width * scale, height * scale);
			if (Texture != NULL && Fullscreen_Pixel()) SDL_SetTextureScaleMode(Texture, SDL_ScaleModeNearest);
			SDL_AtomicSet(&PixelsChanged, 1);
		}
		if (!drawn && Texture != NULL) {
			void * texels = NULL;
			int texel_pitch = 0;
			// A moved cursor alone draws over the picture the texture already holds.
			if (SDL_AtomicSet(&PixelsChanged, 0) != 0 && SDL_LockTexture(Texture, NULL, &texels, &texel_pitch) == 0) {
				Convert_Primary(pixels, PrimaryPitch, texels, texel_pitch, width * scale, height * scale);
				SDL_UnlockTexture(Texture);
			}
			for (int i = 0; i < count; i++) {
				RA2_Zoom_Region const & r = regions[i];
				SDL_Rect src = { (int)lroundf(r.CanvasX * scale), (int)lroundf(r.CanvasY * scale), (int)lroundf(r.CanvasW * scale), (int)lroundf(r.CanvasH * scale) };
				SDL_FRect dst = { r.ScreenX, r.ScreenY, r.ScreenW, r.ScreenH };
				SDL_RenderCopyF(Renderer, Texture, &src, &dst);
			}
			drawn = true;
		}
		if (drawn) {
			int mouse_x = Virtual_Pointer() ? ScriptX : LastMouseX, mouse_y = Virtual_Pointer() ? ScriptY : LastMouseY;
			// The replay buttons are laid out on the game's surfaces; the command bar moves with the zoom.
			int game_x, game_y;
			To_Game(mouse_x, mouse_y, &game_x, &game_y);
			int shift = RA2_Zoom_Command_Bar_Shift();
			SDL_Rect view;
			SDL_RenderGetViewport(Renderer, &view);
			if (shift != 0) {
				SDL_Rect moved = { view.x, view.y - shift, view.w, view.h + shift };
				SDL_RenderSetViewport(Renderer, &moved);
			}
			RA2_Replay_Draw_Overlay(Renderer, game_x, game_y);
			if (shift != 0) SDL_RenderSetViewport(Renderer, &view);
			RA2_Zoom_Draw_Overlay(Renderer, mouse_x, mouse_y);
			Presented_Mouse_X = mouse_x;
			Presented_Mouse_Y = mouse_y;
			char fps[16];
			snprintf(fps, sizeof(fps), "%d", Shown_Fps);
			RA2_Draw_Corner_Text(Renderer, fps, shown_width - 4, 4, 2);
		}
		Dump_Frame(pixels);
	}
	SDL_RenderPresent(Renderer);
	Shown_Frames++;
}

void RA2_Video_Present_If_Dirty(void)
{
	if (SDL_AtomicGet(&Dirty) && !Frames_Running() && SDL_GetTicks() - LastPresent >= 8) {
		RA2_Video_Present();
	}
}

bool RA2_Cursor_High_Refresh(void)
{
	return Cursor_High_Refresh;
}

// Shows the last frame again with the cursor where the pointer is now, when it or the view has
// moved and the display is due a new picture.
static void Refresh_Cursor(void)
{
	if (!Cursor_High_Refresh || Renderer == NULL) return;
	int x = Virtual_Pointer() ? ScriptX : LastMouseX, y = Virtual_Pointer() ? ScriptY : LastMouseY;
	if (x == Presented_Mouse_X && y == Presented_Mouse_Y && !RA2_Zoom_Scrolling()) return;
	if (RA2_Zoom_Awaiting_Draw()) return;
	if (Present_Due()) RA2_Video_Present();
}

// The game's waits between frames: picks up pointer moves and refreshes the cursor meanwhile.
// Asking the system for events costs more than most frames' logic, so loops that ask over and
// over reach it at most 250 times a second.
static Uint32 Events_Polled = 0;

static void Poll_Events(void)
{
	Events_Polled = SDL_GetTicks();
	SDL_Event event;
	while (SDL_PollEvent(&event)) {
		Translate_Event(event);
	}
}

extern "C" void RA2_Video_Idle(void)
{
	if (!Cursor_High_Refresh || Window == NULL || !On_Main_Thread() || Pumping) return;
	// Waits ask only when the display is due a picture, and at least 60 times a second.
	Uint32 since = SDL_GetTicks() - Events_Polled;
	if (since < 4 || (since < 16 && !Present_Due(false))) return;
	Pumping = true;
	Poll_Events();
	Pumping = false;
	Refresh_Cursor();
}

void RA2_Video_Set_Palette(unsigned char const * palette)
{
	memcpy(Palette, palette, sizeof(Palette));
}

/*
** Message queue.
*/
void RA2_Window_Set_Procedure(RA2_WNDPROC proc)
{
	Procedure = proc;
}

void RA2_Post_Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	Ensure_Queue();
	MSG msg;
	msg.hwnd = window;
	msg.message = message;
	msg.wParam = wparam;
	msg.lParam = lparam;
	msg.time = SDL_GetTicks();
	POINT pt = { 0, 0 };
	if (Window != NULL && On_Main_Thread()) Live_Cursor_Pos(&pt);
	msg.pt = pt;
	SDL_LockMutex(QueueLock);
	Queue.push_back(msg);
	SDL_UnlockMutex(QueueLock);
}

void RA2_Post_Quit_Message(int code)
{
	RA2_Post_Message(NULL, WM_QUIT, (WPARAM)code, 0);
}

static void Run_Input_Script(void);
bool RA2_Debug_Dump_Surface(char const * name, char const * path);
extern "C" void RA2_Inspect_Service(void);

void RA2_Pump_Events(void)
{
	if (!On_Main_Thread() || Pumping) return;
	Pumping = true;
	if (SDL_WasInit(SDL_INIT_VIDEO) && SDL_GetTicks() - Events_Polled >= 4) {
		Poll_Events();
		Touch_Update();
	}
	Run_Input_Script();
	RA2_Inspect_Service();
	RA2_Poll_Sockets();
	if (RA2_Menu_Pointer_Shown()) {
		int x = Virtual_Pointer() ? ScriptX : LastMouseX, y = Virtual_Pointer() ? ScriptY : LastMouseY;
		if (x != Presented_Mouse_X || y != Presented_Mouse_Y) SDL_AtomicSet(&Dirty, 1);
	}
	RA2_Video_Present_If_Dirty();
	Pumping = false;
	Refresh_Cursor();
}

// The mouse buttons as the game was last told by its messages, the game frames begun since it
// was last told of a change, and a change still waiting: its point and the frames it has waited.
static Uint32 GameButtons = 0;
static int ButtonSteps = 1;
static bool HoldingButton = false;
static POINT HeldPoint;
static int HeldSteps = 0;
static POINT PressPoint;
static Uint32 LastGameStep = 0;

void RA2_Video_Game_Step(void)
{
	if (ButtonSteps < 1) ButtonSteps++;
	if (HoldingButton && HeldSteps < 3) HeldSteps++;
	LastGameStep = SDL_GetTicks();
	if (LastGameStep == 0) LastGameStep = 1;
}

// While the cursor runs ahead of the game, each game frame sees at most one button change, and the
// end of a drag waits three frames at its point so the game's selection box reaches it first.
static bool Pace_Buttons(void)
{
	return Cursor_High_Refresh && LastGameStep != 0 && SDL_GetTicks() - LastGameStep < 250;
}

static Uint32 Button_Change(UINT message, Uint32 buttons)
{
	switch (message) {
		case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return buttons | SDL_BUTTON_LMASK;
		case WM_LBUTTONUP: return buttons & ~SDL_BUTTON_LMASK;
		case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return buttons | SDL_BUTTON_RMASK;
		case WM_RBUTTONUP: return buttons & ~SDL_BUTTON_RMASK;
		case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return buttons | SDL_BUTTON_MMASK;
		case WM_MBUTTONUP: return buttons & ~SDL_BUTTON_MMASK;
	}
	return buttons;
}

static bool Is_Button_Message(UINT message)
{
	return message >= WM_LBUTTONDOWN && message <= WM_MBUTTONDBLCLK;
}

// The keys as of the key messages the game has taken, which GetKeyState reports on Windows.
static Uint8 MessageKeys[256];

static void Take_Key_Message(MSG const & msg)
{
	if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) MessageKeys[msg.wParam & 0xFF] = 1;
	if (msg.message == WM_KEYUP || msg.message == WM_SYSKEYUP) MessageKeys[msg.wParam & 0xFF] = 0;
}

// A key as of the messages taken so far, or as it is now when no message waits and no script types.
static bool Message_Key_Down(int vk, bool * known)
{
	*known = false;
	if (QueueLock == NULL) return false;
	SDL_LockMutex(QueueLock);
	bool waiting = !Queue.empty();
	SDL_UnlockMutex(QueueLock);
	if (!waiting && !ScriptActive) return false;
	*known = true;
	switch (vk) {
		case VK_LCONTROL: case VK_RCONTROL: vk = VK_CONTROL; break;
		case VK_LSHIFT: case VK_RSHIFT: vk = VK_SHIFT; break;
		case VK_LMENU: case VK_RMENU: vk = VK_MENU; break;
	}
	return MessageKeys[vk & 0xFF] != 0;
}

bool RA2_Video_Left_Release(int * x, int * y)
{
	if (QueueLock == NULL) return false;
	bool found = false;
	SDL_LockMutex(QueueLock);
	for (std::deque<MSG>::iterator it = Queue.begin(); it != Queue.end(); ++it) {
		if (it->message == WM_LBUTTONUP) {
			*x = (short)LOWORD(it->lParam);
			*y = (short)HIWORD(it->lParam);
			found = true;
			break;
		}
	}
	SDL_UnlockMutex(QueueLock);
	return found;
}

bool RA2_Peek_Message(MSG * msg, HWND window, UINT filter_min, UINT filter_max, bool remove)
{
	Ensure_Queue();
	RA2_Pump_Events();
	bool found = false;
	bool pace = Pace_Buttons();
	HoldingButton = false;
	SDL_LockMutex(QueueLock);
	for (std::deque<MSG>::iterator it = Queue.begin(); it != Queue.end(); ++it) {
		// A second button change waits for the next game frame, and everything after it too.
		if (pace && Is_Button_Message(it->message)) {
			int x = (short)LOWORD(it->lParam), y = (short)HIWORD(it->lParam);
			bool drag_end = (it->message == WM_LBUTTONUP || it->message == WM_RBUTTONUP || it->message == WM_MBUTTONUP)
				&& (x - PressPoint.x) * (x - PressPoint.x) + (y - PressPoint.y) * (y - PressPoint.y) > 4 * 4;
			if (ButtonSteps < 1 || (drag_end && HeldSteps < 3)) {
				HoldingButton = true;
				HeldPoint.x = x;
				HeldPoint.y = y;
				break;
			}
		}
		if (Message_Matches(*it, window, filter_min, filter_max)) {
			*msg = *it;
			if (remove && Is_Button_Message(it->message)) {
				GameButtons = Button_Change(it->message, GameButtons);
				ButtonSteps = 0;
				HeldSteps = 0;
				PressPoint.x = (short)LOWORD(it->lParam);
				PressPoint.y = (short)HIWORD(it->lParam);
			}
			if (remove) Take_Key_Message(*it);
			if (remove) Queue.erase(it);
			found = true;
			break;
		}
	}
	SDL_UnlockMutex(QueueLock);
	return found;
}

bool RA2_Get_Message(MSG * msg, HWND window, UINT filter_min, UINT filter_max)
{
	while (!RA2_Peek_Message(msg, window, filter_min, filter_max, true)) {
		SDL_Delay(1);
	}
	return msg->message != WM_QUIT;
}

LRESULT RA2_Dispatch_Message(MSG const * msg)
{
	if (msg->hwnd == &MainWindowObject && Procedure != NULL) {
		return Procedure(msg->hwnd, msg->message, msg->wParam, msg->lParam);
	}
	return 0;
}

LRESULT RA2_Send_Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (window == &MainWindowObject && Procedure != NULL) {
		return Procedure(window, message, wparam, lparam);
	}
	return 0;
}

LRESULT RA2_Def_Window_Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message) {
		case WM_SYSCOMMAND:
			if ((wparam & 0xFFF0) == SC_CLOSE) {
				return RA2_Send_Message(window, WM_CLOSE, 0, 0);
			}
			if ((wparam & 0xFFF0) == SC_MINIMIZE && Window != NULL) {
				SDL_MinimizeWindow(Window);
			}
			if ((wparam & 0xFFF0) == SC_RESTORE && Window != NULL) {
				SDL_RestoreWindow(Window);
			}
			return 0;

		case WM_CLOSE:
			RA2_Window_Destroy(window);
			return 0;

		case WM_ERASEBKGND:
			return 1;

		case WM_NCHITTEST:
			return 1;

		case WM_MOUSEACTIVATE:
			return 1;
	}
	return 0;
}

/*
** Input state.
*/
short RA2_Get_Async_Key_State(int vk)
{
	if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON) {
		Uint32 buttons = Virtual_Pointer() ? ScriptButtons : SDL_GetMouseState(NULL, NULL);
		if (Pace_Buttons()) buttons = GameButtons;
		Uint32 mask = vk == VK_LBUTTON ? SDL_BUTTON_LMASK : (vk == VK_RBUTTON ? SDL_BUTTON_RMASK : SDL_BUTTON_MMASK);
		return (buttons & mask) ? (short)0x8000 : 0;
	}
	Uint8 const * keys = SDL_GetKeyboardState(NULL);
	return VK_Down(vk, keys) ? (short)0x8000 : 0;
}

short RA2_Get_Key_State(int vk)
{
	short state = RA2_Get_Async_Key_State(vk);
	bool known = false;
	bool down = vk != VK_LBUTTON && vk != VK_RBUTTON && vk != VK_MBUTTON && Message_Key_Down(vk, &known);
	if (known) state = down ? (short)0x8000 : 0;
	SDL_Keymod mod = SDL_GetModState();
	if ((vk == VK_CAPITAL && (mod & KMOD_CAPS)) || (vk == VK_NUMLOCK && (mod & KMOD_NUM)) || (vk == VK_SCROLL && (mod & KMOD_SCROLL))) {
		state |= 1;
	}
	return state;
}

// While a button change waits for the game, the game sees the pointer where that change happened.
bool RA2_Get_Cursor_Pos(POINT * point)
{
	if (HoldingButton && Pace_Buttons()) {
		*point = HeldPoint;
		return true;
	}
	return Live_Cursor_Pos(point);
}

bool Live_Cursor_Pos(POINT * point)
{
	int x, y;
	if (Virtual_Pointer()) {
		To_Game(ScriptX, ScriptY, &x, &y);
		point->x = x;
		point->y = y;
		return true;
	}
	int wx = 0, wy = 0;
	SDL_GetMouseState(&wx, &wy);
	if (Pointer_In_Window(wx, wy)) {
		Window_To_Logical(wx, wy, &x, &y);
		LastMouseX = x;
		LastMouseY = y;
	} else {
		Remembered_Mouse(&x, &y);
	}
	To_Game(x, y, &x, &y);
	point->x = x;
	point->y = y;
	return true;
}

void RA2_Set_Cursor_Pos(int x, int y)
{
	RA2_Zoom_Canvas_To_Screen(x, y, &x, &y);
	if (Virtual_Pointer()) {
		ScriptX = x;
		ScriptY = y;
		return;
	}
	if (Window == NULL || !On_Main_Thread()) return;
	LastMouseX = x;
	LastMouseY = y;
	int wx = x, wy = y;
	if (Renderer != NULL) {
		SDL_RenderLogicalToWindow(Renderer, (float)x, (float)y, &wx, &wy);
	}
	SDL_WarpMouseInWindow(Window, wx, wy);
}

void RA2_Confine_Cursor(RECT const * rect)
{
	if (rect == NULL) {
		MouseConfined = false;
	} else {
		int x0 = rect->left, y0 = rect->top, x1 = rect->right, y1 = rect->bottom;
		if (x1 > x0 && y1 > y0) {
			RA2_Zoom_Canvas_To_Screen(x0, y0, &x0, &y0);
			RA2_Zoom_Canvas_To_Screen(x1 - 1, y1 - 1, &x1, &y1);
			x1++;
			y1++;
		}
		int lx0 = x0, ly0 = y0, lx1 = x1, ly1 = y1;
		if (Renderer != NULL) {
			SDL_RenderLogicalToWindow(Renderer, (float)lx0, (float)ly0, &x0, &y0);
			SDL_RenderLogicalToWindow(Renderer, (float)lx1, (float)ly1, &x1, &y1);
		}
		ConfineRect.x = x0;
		ConfineRect.y = y0;
		ConfineRect.w = x1 - x0;
		ConfineRect.h = y1 - y0;
		MouseConfined = ConfineRect.w > 0 && ConfineRect.h > 0;
	}
	if (On_Main_Thread()) Update_Confinement();
}

void RA2_Capture_Mouse(bool capture)
{
	if (On_Main_Thread()) SDL_CaptureMouse(capture ? SDL_TRUE : SDL_FALSE);
}

/*
** The character a key produces on a US keyboard under the given key state, as ToAscii reports.
*/
int RA2_VK_To_Ascii(int vk, int, unsigned char const * key_state, unsigned short * out)
{
	static char const _digits_shifted[] = ")!@#$%^&*(";
	bool shift = key_state != NULL && (key_state[VK_SHIFT] & 0x80);
	bool ctrl = key_state != NULL && (key_state[VK_CONTROL] & 0x80);
	bool alt = key_state != NULL && (key_state[VK_MENU] & 0x80);
	bool caps = key_state != NULL && (key_state[VK_CAPITAL] & 0x01);
	int ch = 0;

	if (vk >= 'A' && vk <= 'Z') {
		if (ctrl && !alt) ch = vk - 'A' + 1;
		else ch = (shift != caps) ? vk : vk - 'A' + 'a';
	} else if (vk >= '0' && vk <= '9') {
		ch = shift ? _digits_shifted[vk - '0'] : vk;
	} else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
		ch = '0' + (vk - VK_NUMPAD0);
	} else {
		switch (vk) {
			case VK_SPACE: ch = ' '; break;
			case VK_RETURN: ch = '\r'; break;
			case VK_BACK: ch = '\b'; break;
			case VK_TAB: ch = '\t'; break;
			case VK_ESCAPE: ch = 0x1B; break;
			case VK_MULTIPLY: ch = '*'; break;
			case VK_ADD: ch = '+'; break;
			case VK_SUBTRACT: ch = '-'; break;
			case VK_DECIMAL: ch = '.'; break;
			case VK_DIVIDE: ch = '/'; break;
			case VK_OEM_1: ch = shift ? ':' : ';'; break;
			case VK_OEM_PLUS: ch = shift ? '+' : '='; break;
			case VK_OEM_COMMA: ch = shift ? '<' : ','; break;
			case VK_OEM_MINUS: ch = shift ? '_' : '-'; break;
			case VK_OEM_PERIOD: ch = shift ? '>' : '.'; break;
			case VK_OEM_2: ch = shift ? '?' : '/'; break;
			case VK_OEM_3: ch = shift ? '~' : '`'; break;
			case VK_OEM_4: ch = shift ? '{' : '['; break;
			case VK_OEM_5: ch = shift ? '|' : '\\'; break;
			case VK_OEM_6: ch = shift ? '}' : ']'; break;
			case VK_OEM_7: ch = shift ? '"' : '\''; break;
		}
	}
	if (ch == 0) return 0;
	if (out != NULL) out[0] = (unsigned short)ch;
	return 1;
}

int RA2_VK_To_Scan(int vk)
{
	return VK_Scan(vk);
}

bool RA2_Mouse_Buttons_Swapped(void)
{
	return false;
}

int RA2_Screen_Width(void)
{
	SDL_DisplayMode mode;
	if (SDL_GetDesktopDisplayMode(0, &mode) == 0) return mode.w;
	return ModeWidth;
}

int RA2_Screen_Height(void)
{
	SDL_DisplayMode mode;
	if (SDL_GetDesktopDisplayMode(0, &mode) == 0) return mode.h;
	return ModeHeight;
}

int RA2_Message_Box(HWND, char const * text, char const * caption, unsigned flags)
{
	SDL_MessageBoxButtonData buttons[3];
	int count = 0;
	int default_result = IDOK;
	switch (flags & 0xF) {
		case MB_OKCANCEL:
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDOK, "OK" };
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDCANCEL, "Cancel" };
			default_result = IDCANCEL;
			break;
		case MB_YESNO:
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Yes" };
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDNO, "No" };
			default_result = IDNO;
			break;
		case MB_YESNOCANCEL:
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Yes" };
			buttons[count++] = { 0, IDNO, "No" };
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDCANCEL, "Cancel" };
			default_result = IDCANCEL;
			break;
		case MB_RETRYCANCEL:
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDRETRY, "Retry" };
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDCANCEL, "Cancel" };
			default_result = IDCANCEL;
			break;
		default:
			buttons[count++] = { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDOK, "OK" };
			break;
	}

	Uint32 kind = SDL_MESSAGEBOX_INFORMATION;
	if ((flags & 0xF0) == MB_ICONERROR) kind = SDL_MESSAGEBOX_ERROR;
	else if ((flags & 0xF0) == MB_ICONWARNING) kind = SDL_MESSAGEBOX_WARNING;

	SDL_MessageBoxData data;
	data.flags = kind;
	data.window = Window;
	data.title = caption != NULL ? caption : "";
	data.message = text != NULL ? text : "";
	data.numbuttons = count;
	data.buttons = buttons;
	data.colorScheme = NULL;

	fprintf(stderr, "[message box] %s: %s\n", data.title, data.message);
	if (SDL_getenv("RA2_NO_MSGBOX") != NULL || Headless()) return default_result;

	if (Window != NULL) RA2_Confine_Cursor(NULL);
	SDL_ShowCursor(SDL_ENABLE);
	int result = default_result;
	if (SDL_ShowMessageBox(&data, &result) != 0) result = default_result;
	SDL_ShowCursor(SDL_DISABLE);
	return result;
}

int RA2_Message_Box_Wide(HWND window, wchar_t const * text, wchar_t const * caption, unsigned flags)
{
	static wchar_t const _empty[1] = { 0 };
	if (text == NULL) text = _empty;
	if (caption == NULL) caption = _empty;
	size_t tlen = 0, clen = 0;
	while (text[tlen]) tlen++;
	while (caption[clen]) clen++;
	char * t = SDL_iconv_string("UTF-8", "UTF-16LE", (char const *)text, (tlen + 1) * 2);
	char * c = SDL_iconv_string("UTF-8", "UTF-16LE", (char const *)caption, (clen + 1) * 2);
	int result = RA2_Message_Box(window, t, c, flags);
	SDL_free(t);
	SDL_free(c);
	return result;
}

// Runs commands appended to the RA2_INPUT_SCRIPT file (wait, move, down, up, rdown, rup, click,
// rclick, drag, key, keydown, keyup, zoom, dump, surface, quit); coordinates are screen pixels.
static void Script_Mouse(UINT message, Uint32 button, bool down, int x, int y)
{
	ScriptX = x;
	ScriptY = y;
	if (message == WM_LBUTTONDOWN && RA2_Zoom_Click(x, y, true)) return;
	if (message == WM_LBUTTONUP && RA2_Zoom_Click(x, y, false)) return;
	bool left = message == WM_LBUTTONDOWN || message == WM_LBUTTONUP;
	if (left) Left_Button_Posting(down, x, y);
	To_Game(x, y, &x, &y);
	if (message == WM_LBUTTONDOWN && RA2_Replay_Click(x, y)) return;
	if (button != 0) {
		if (down) ScriptButtons |= button;
		else ScriptButtons &= ~button;
	}
	RA2_Post_Message(&MainWindowObject, message, Mouse_Key_Flags(), MAKELONG(x, y));
	if (left) Left_Button_Posted(down);
}

static void Script_Key(char const * name, bool down)
{
	SDL_KeyboardEvent key;
	memset(&key, 0, sizeof(key));
	key.keysym.scancode = SDL_GetScancodeFromName(name);
	if (key.keysym.scancode == SDL_SCANCODE_UNKNOWN) {
		fprintf(stderr, "[script] unknown key %s\n", name);
		return;
	}
	if (down && RA2_Replay_Key(SDL_GetKeyFromScancode(key.keysym.scancode))) return;
	Post_Key(key, down);
}

static void Run_Input_Script(void)
{
	static FILE * file = NULL;
	static bool opened = false;
	static std::deque<std::string> queue;
	static Uint32 resume = 0;
	static char dump_path[512];

	if (!opened) {
		opened = true;
		char const * path = SDL_getenv("RA2_INPUT_SCRIPT");
		if (path != NULL) {
			file = fopen(path, "r");
			ScriptActive = file != NULL;
			if (file == NULL) fprintf(stderr, "[script] cannot open %s\n", path);
		}
	}
	if (file == NULL) return;

	char line[512];
	while (fgets(line, sizeof(line), file) != NULL) {
		size_t n = strlen(line);
		if (n == 0 || line[n - 1] != '\n') {
			fseek(file, -(long)n, SEEK_CUR);
			break;
		}
		line[n - 1] = 0;
		if (line[0] != 0 && line[0] != '#') queue.push_back(line);
	}
	clearerr(file);

	while (!queue.empty() && SDL_GetTicks() >= resume) {
		std::string command = queue.front();
		queue.pop_front();
		char verb[32] = "";
		char text[256] = "";
		int a = 0, b = 0, c = 0, d = 0;
		sscanf(command.c_str(), "%31s %d %d %d %d", verb, &a, &b, &c, &d);
		sscanf(command.c_str(), "%*s %255[^\n]", text);
		fprintf(stderr, "[script] %s\n", command.c_str());
		if (strcmp(verb, "wait") == 0) {
			resume = SDL_GetTicks() + a;
		} else if (strcmp(verb, "move") == 0) {
			Script_Mouse(WM_MOUSEMOVE, 0, false, a, b);
		} else if (strcmp(verb, "down") == 0) {
			Script_Mouse(WM_LBUTTONDOWN, SDL_BUTTON_LMASK, true, a, b);
		} else if (strcmp(verb, "up") == 0) {
			Script_Mouse(WM_LBUTTONUP, SDL_BUTTON_LMASK, false, a, b);
		} else if (strcmp(verb, "rdown") == 0) {
			Script_Mouse(WM_RBUTTONDOWN, SDL_BUTTON_RMASK, true, a, b);
		} else if (strcmp(verb, "rup") == 0) {
			Script_Mouse(WM_RBUTTONUP, SDL_BUTTON_RMASK, false, a, b);
		} else if (strcmp(verb, "click") == 0 || strcmp(verb, "rclick") == 0) {
			bool right = verb[0] == 'r';
			char buffer[64];
			Script_Mouse(WM_MOUSEMOVE, 0, false, a, b);
			snprintf(buffer, sizeof(buffer), "%s %d %d", right ? "rup" : "up", a, b);
			queue.push_front(buffer);
			queue.push_front("wait 60");
			snprintf(buffer, sizeof(buffer), "%s %d %d", right ? "rdown" : "down", a, b);
			queue.push_front(buffer);
			queue.push_front("wait 60");
		} else if (strcmp(verb, "drag") == 0) {
			char buffer[64];
			Script_Mouse(WM_MOUSEMOVE, 0, false, a, b);
			Script_Mouse(WM_LBUTTONDOWN, SDL_BUTTON_LMASK, true, a, b);
			snprintf(buffer, sizeof(buffer), "up %d %d", c, d);
			queue.push_front(buffer);
			queue.push_front("wait 100");
			snprintf(buffer, sizeof(buffer), "move %d %d", c, d);
			queue.push_front(buffer);
			queue.push_front("wait 100");
			snprintf(buffer, sizeof(buffer), "move %d %d", (a + c) / 2, (b + d) / 2);
			queue.push_front(buffer);
			queue.push_front("wait 100");
		} else if (strcmp(verb, "key") == 0) {
			Script_Key(text, true);
			char buffer[300];
			snprintf(buffer, sizeof(buffer), "keyup %s", text);
			queue.push_front(buffer);
			queue.push_front("wait 60");
		} else if (strcmp(verb, "keydown") == 0) {
			Script_Key(text, true);
		} else if (strcmp(verb, "keyup") == 0) {
			Script_Key(text, false);
		} else if (strcmp(verb, "stats") == 0) {
			fprintf(stderr, "[stats] %s %u ms, %d drawn, %d shown, %d logic\n", text, SDL_GetTicks(), Game_Frames, Shown_Frames, (int)Frame);
		} else if (strcmp(verb, "text") == 0) {
			Post_Text(text);
		} else if (strcmp(verb, "focus") == 0) {
			Post_Activation(a != 0);
		} else if (strcmp(verb, "zoom") == 0) {
			RA2_Zoom_Command(text);
		} else if (strcmp(verb, "dump") == 0) {
			snprintf(dump_path, sizeof(dump_path), "%s", text);
			DumpRequest = dump_path;
			SDL_AtomicSet(&Dirty, 1);
		} else if (strcmp(verb, "surface") == 0) {
			char name[32] = "", path[256] = "";
			sscanf(text, "%31s %255s", name, path);
			if (!RA2_Debug_Dump_Surface(name, path)) fprintf(stderr, "[script] no surface %s\n", name);
		} else if (strcmp(verb, "quit") == 0) {
			RA2_Post_Message(&MainWindowObject, WM_SYSCOMMAND, SC_CLOSE, 0);
		} else {
			fprintf(stderr, "[script] unknown command\n");
		}
	}
}
