// SPDX-License-Identifier: MIT
// Window, presentation, input and audio services of the SDL build, called from game code.
#pragma once

// Window and presentation. The window has one client area the size of the video mode; screen
// and client coordinates are the same, in video-mode pixels.
HWND RA2_Window_Create(char const * title, int width, int height, bool windowed);
void RA2_Window_Destroy(HWND window);
HWND RA2_Window_Handle(void);
void RA2_Window_Set_Title(char const * title);
void RA2_Window_Show_Cursor(bool show);
void RA2_Window_Client_Rect(RECT * rect);
void RA2_Window_Raise(void);
bool RA2_Video_Set_Mode(int width, int height, int bits_per_pixel);
void RA2_Video_Reset_Mode(void);
void RA2_Video_Set_Primary(void * pixels, int width, int height, int pitch);
void RA2_Video_Mark_Dirty(void);
void RA2_Video_Game_Frame(void);
bool RA2_Video_Fps_Argument(char const * arg);
// Replaces a resolution read from RA2MD.INI with the one --resolution gave, if any.
void RA2_Resolution_Override(int * width, int * height);
// Turns the --resolution size back into the file's own before the settings are saved.
void RA2_Resolution_To_Save(int * width, int * height);
void RA2_Video_Present(void);
// True while another application is in front on the Mac: the game goes on and nothing is drawn.
bool RA2_Runs_Unfocused(void);
void RA2_Video_Present_If_Dirty(void);
void RA2_Video_Set_Palette(unsigned char const * palette);

// Message queue: the window procedure registered here receives every input, focus and posted
// message, in order, as the Windows message loop would deliver it.
typedef LRESULT (CALLBACK * RA2_WNDPROC)(HWND, UINT, WPARAM, LPARAM);
void RA2_Window_Set_Procedure(RA2_WNDPROC proc);
void RA2_Post_Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
void RA2_Post_Quit_Message(int code);
bool RA2_Peek_Message(MSG * msg, HWND window, UINT filter_min, UINT filter_max, bool remove);
bool RA2_Get_Message(MSG * msg, HWND window, UINT filter_min, UINT filter_max);
void RA2_Pump_Events(void);
LRESULT RA2_Dispatch_Message(MSG const * msg);
LRESULT RA2_Send_Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
LRESULT RA2_Def_Window_Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);

// Input state, as GetAsyncKeyState/GetKeyState/GetCursorPos report it.
short RA2_Get_Async_Key_State(int vk);
short RA2_Get_Key_State(int vk);
bool RA2_Get_Cursor_Pos(POINT * point);
void RA2_Set_Cursor_Pos(int x, int y);
void RA2_Confine_Cursor(RECT const * rect);
void RA2_Capture_Mouse(bool capture);
int RA2_VK_To_Ascii(int vk, int scan, unsigned char const * key_state, unsigned short * out);
int RA2_VK_To_Scan(int vk);
bool RA2_Mouse_Buttons_Swapped(void);
int RA2_Screen_Width(void);
int RA2_Screen_Height(void);
int RA2_Message_Box(HWND window, char const * text, char const * caption, unsigned flags);
int RA2_Message_Box_Wide(HWND window, wchar_t const * text, wchar_t const * caption, unsigned flags);

// Audio: one SDL device mixes every voice. A voice is a ring buffer of PCM the game writes while
// the device plays it, at its own rate, with attenuation and pan in hundredths of a decibel.
struct RA2Voice;
bool RA2_Audio_Open(int rate, int bits, int channels);
void RA2_Audio_Close(void);
bool RA2_Audio_Is_Open(void);
void RA2_Audio_Pause(bool pause);
RA2Voice * RA2_Voice_Create(int rate, int bits, int channels, int bytes);
void RA2_Voice_Destroy(RA2Voice * voice);
unsigned char * RA2_Voice_Buffer(RA2Voice * voice);
int RA2_Voice_Size(RA2Voice * voice);
unsigned RA2_Voice_Get_Position(RA2Voice * voice);
void RA2_Voice_Set_Position(RA2Voice * voice, unsigned position);
void RA2_Voice_Play(RA2Voice * voice, bool loop);
void RA2_Voice_Stop(RA2Voice * voice);
bool RA2_Voice_Is_Playing(RA2Voice * voice);
bool RA2_Voice_Is_Looping(RA2Voice * voice);
void RA2_Voice_Set_Volume(RA2Voice * voice, int attenuation);
void RA2_Voice_Set_Pan(RA2Voice * voice, int pan);
void RA2_Voice_Set_Frequency(RA2Voice * voice, int rate);
int RA2_Voice_Get_Frequency(RA2Voice * voice);
