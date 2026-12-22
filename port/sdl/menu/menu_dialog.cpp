// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include "menu_dialog.h"
#include "ra2_sdl.h"
#include "media/sdl_speed.h"

#include "_surface.h"
#include "_xmouse.h"
#include "bitfont.h"
#include "bsurface.h"
#include "convert.h"
#include "draw.h"
#include "dsurface.h"
#include "keyboard.h"
#include "_keyboar.h"
#include "_rules.h"
#include "misc.h"
#include "rgb.h"
#include "rules.h"
#include "scenario.h"
#include "session.h"
#include "shapeset.h"
#include "srfcache.h"
#include "stringtable.h"
#include "voc.h"

#include <string.h>
#include <wchar.h>

#include "dialog_templates.inc"

void RA2_Zoom_Suspend(void);
bool RA2_Runs_Unfocused(void);
void RA2_Zoom_Resume(void);

void ODInitMasks(void);
void ODCacheImages(void);

namespace UI { bool Updated(void); }

namespace OwnerDraw {
	void Initialize(void);
	extern int PrimaryTextColor;
	extern int ListSelectionFillColor;
	extern int BevelLightColor;
	extern int BevelShadowColor;
	extern int CaretColor;
	extern SHPStruct * SmallButtonAnimShape;
	extern SHPStruct * SideButtonShape;
	extern SHPStruct * CloseButtonShape;
	ConvertClass * GetSmallButtonAnimConvert(void);
	ConvertClass * GetSideButtonConvert(void);
	int __fastcall DrawWideText(Surface * surface, wchar_t const * text, LTRBStruct * rect, BitFont * font, unsigned color, int style, int p5, int p6, int p7, int p8);
	void DrawBeveledBorder(Surface & surface, Rect const & rect, int offset, int color);
}

int ODColorToHiColor(COLORREF color);
void __fastcall ODFillRectTrans(Rect * rect, Surface * surface, unsigned short color, int alpha);
extern RGBClass DAT_00B0FA94;
extern char const * DAT_00833654;
extern bool UserInputLocked;

bool FUN_0072E260(void);
ConvertClass * FUN_0072E280(void);
void __fastcall FUN_0072E450(Surface * surface, Rect const * area, bool flag);
void __fastcall FUN_0072E730(Surface * surface, Rect const * area, ConvertClass * convert, SHPStruct * shape800, SHPStruct * shape);
void __fastcall FUN_0072E860(Surface * surface, Rect const * clip);
void __fastcall FUN_0072E8C0(Surface * surface, Rect const * clip);
void __fastcall FUN_0072E920(Surface * surface, Rect const * clip);
void __fastcall FUN_0072F540(Surface * surface, Rect const * area, bool flag);
ConvertClass * FUN_0072AFF0(void);
ConvertClass * FUN_0072B010(void);
ConvertClass * FUN_0072B030(void);
ConvertClass * FUN_0072B050(void);
ConvertClass * FUN_0072B9D0(void);
ConvertClass * FUN_0072BBB0(void);
ConvertClass * FUN_0072BD90(void);
ConvertClass * FUN_0072BF70(void);
ConvertClass * FUN_0072C150(void);
ConvertClass * FUN_0072C330(void);
ConvertClass * FUN_0072C510(void);
ConvertClass * FUN_0072C6F0(void);
ConvertClass * FUN_0072C8D0(void);
ConvertClass * FUN_0072CAB0(void);
ConvertClass * FUN_0072CE50(void);
ConvertClass * FUN_0072D030(void);
ConvertClass * FUN_0072D210(void);
ConvertClass * FUN_0072D450(void);
ConvertClass * FUN_0072D820(void);
ConvertClass * FUN_0072DAE0(void);
extern SHPStruct * DAT_00B0F9E8;
extern SHPStruct * DAT_00B0FA04;
extern SHPStruct * DAT_00B0FA18;
extern SHPStruct * DAT_00B0FA30;
extern SHPStruct * DAT_00B0FA4C;
extern SHPStruct * DAT_00B0FA60;
extern SHPStruct * DAT_00B0FA64;
extern SHPStruct * DAT_00B0FA6C;
extern SHPStruct * DAT_00B0FA98;
extern SHPStruct * DAT_00B0FA9C;
extern SHPStruct * DAT_00B0FAAC;
extern SHPStruct * DAT_00B0FAB8;
extern SHPStruct * DAT_00B0FB0C;
extern SHPStruct * DAT_00B0FB1C;
extern SHPStruct * DAT_00B0FB2C;
extern SHPStruct * DAT_00B0FB34;
extern SHPStruct * DAT_00B0FB50;
extern SHPStruct * DAT_00B0FB54;
extern SHPStruct * DAT_00B0FC80;
extern SHPStruct * DAT_00B0FC84;
extern SHPStruct * DAT_00B0FC88;
extern SHPStruct * DAT_00B0FC8C;

#define RA2MENU_STYLE_DISABLED 0x08000000u
#define RA2MENU_STYLE_VISIBLE 0x10000000u
#define RA2MENU_STYLE_GROUP 0x00020000u
#define RA2MENU_KEY_ID_MASK 0x3FFF
#define RA2MENU_SCROLL_WIDTH 12

RA2MenuDialogTemplate const * RA2Menu_Find_Template(int resource)
{
	for (unsigned i = 0; i < sizeof(DialogTemplates) / sizeof(DialogTemplates[0]); i++) {
		if (DialogTemplates[i].ID == resource) {
			return &DialogTemplates[i];
		}
	}
	return NULL;
}

int RA2Menu_DLU_X(int units)
{
	return (units * 6 + 2) / 4;
}

int RA2Menu_DLU_Y(int units)
{
	return (units * 13 + 4) / 8;
}

// Shell dialogs drawn full-screen over the interface art, as ownrdraw classifies them.
static bool Is_Shell_Dialog(int type)
{
	static int const ids[] = {
		0x10c, 0x94, 0xb6, 0xa3, 0x73, 0xd8, 0xbbb, 0xf5, 0x105, 0xd5, 0xe2, 0x2b5, 0xb7, 0x2b4,
		0x101, 0x129, 0xbc6, 0xbc7, 0x10b, 0xd7, 0x108, 0xbc, 0xbd, 0xbb, 0xb5, 0xbba, 0xff, 0xea,
		0x6b, 0x100, 0x102, 0xb8, 0xd6, 0x103, 0xd4, 0x125, 0x122, 0x112, 0xe7, 0x116, 0xfe,
		0x10f, 0x11d, 0x11c, 0x117, 0x114, 0xe6, 0xf3, 0xf4, 0x2bc, 0x10e, 0xfb
	};
	for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		if (ids[i] == type) return true;
	}
	return false;
}

// Pop-up dialogs drawn over the screen behind them.
static bool Is_Popup_Dialog(int type)
{
	static int const ids[] = {
		0x10d, 0xd9, 0xf0, 0xce, 0x120, 0x121, 0x115, 0xd3, 0xcf, 0x11f, 0xc3, 0x11b, 0xe1,
		0x11e, 0xc4, 0x130, 0xd0, 0xfc, 0x126
	};
	for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
		if (ids[i] == type) return true;
	}
	return false;
}

static void Copy_Wide(wchar_t * out, wchar_t const * in, int size)
{
	int i = 0;
	if (in != NULL) {
		for (; in[i] && i < size - 1; i++) out[i] = in[i];
	}
	out[i] = 0;
}

static void Resolve_Text(char const * text, wchar_t * out, int size)
{
	out[0] = 0;
	if (text == NULL) return;
	char label[256];
	int len = (int)strlen(text);
	if (len >= (int)sizeof(label)) len = sizeof(label) - 1;
	memcpy(label, text, len);
	label[len] = 0;
	bool is_label = strchr(label, ':') != NULL && strchr(label, ' ') == NULL;
	if (strncmp(label, "TXT_", 4) == 0) is_label = true;
	if (is_label) {
		Copy_Wide(out, StringTable::LoadString(label, NULL, __FILE__, __LINE__), size);
		return;
	}
	int i = 0;
	for (; label[i] && i < size - 1; i++) out[i] = (unsigned char)label[i];
	out[i] = 0;
}

static int Font_Height(void)
{
	BitFont * font = BitFont::Instance;
	if (font != NULL && font->InternalPTR != NULL) {
		return font->InternalPTR->FontHeight;
	}
	return 12;
}

static bool Inside(Rect const & r, int x, int y)
{
	return x >= r.X && y >= r.Y && x < r.X + r.Width && y < r.Y + r.Height;
}

RA2MenuControl::RA2MenuControl(RA2MenuDialog * dialog, RA2MenuControlTemplate const & tpl, Rect const & rect) :
	ControlClass(tpl.ID & RA2MENU_KEY_ID_MASK, rect.X, rect.Y, rect.Width, rect.Height, LEFTPRESS | LEFTHELD | LEFTRELEASE | LEFTUP | RIGHTPRESS, true),
	Dialog(dialog),
	Template(&tpl),
	Kind(tpl.Kind),
	Style(tpl.Style),
	Area(rect),
	IsVisible((tpl.Style & RA2MENU_STYLE_VISIBLE) != 0),
	IsHover(false),
	IsPressed(false),
	IsChecked(false),
	TextColor(-1),
	Selected(-1),
	TopIndex(0),
	Minimum(0),
	Maximum(100),
	Position(0),
	IsDragging(false),
	EditBuffer(NULL),
	Edit(NULL)
{
	Resolve_Text(tpl.Text, Text, sizeof(Text) / sizeof(Text[0]));
	if (tpl.Style & RA2MENU_STYLE_DISABLED) {
		Disable();
	}
}

RA2MenuControl::~RA2MenuControl(void)
{
	delete Edit;
	delete [] EditBuffer;
}

int RA2MenuControl::Visible_Rows(void) const
{
	int rows = Area.Height / (Font_Height() + 2);
	return rows > 0 ? rows : 1;
}

int RA2MenuControl::Action(unsigned flags, KeyNumType & key, int modifier)
{
	if (!IsVisible || IsDisabled) {
		return false;
	}
	int mx = MouseCursor->Get_Mouse_X();
	int my = MouseCursor->Get_Mouse_Y();
	bool inside = Inside(Area, mx, my);
	int activated = 0;

	switch (Kind) {
		case RA2MENU_BUTTON: {
			int type = Style & 0xF;
			if (type == 0x7) {
				return false;
			}
			if (type == 0x2 || type == 0x3) {
				if (flags & LEFTPRESS) {
					IsChecked = !IsChecked;
					VocClass::PlayGlobal(Rule->GUICheckboxSound, 1.0f, 0x2000);
					activated = 1;
				}
				break;
			}
			if (type == 0x4 || type == 0x9) {
				if (flags & LEFTPRESS) {
					Dialog->Set_Check(Template->ID, true);
					VocClass::PlayGlobal(Rule->GUICheckboxSound, 1.0f, 0x2000);
					activated = 1;
				}
				break;
			}
			if (flags & LEFTPRESS) {
				IsPressed = true;
				VocClass::PlayGlobal(Rule->GUIMainButtonSound, 1.0f, 0x2000);
			} else if (flags & LEFTHELD) {
				IsPressed = inside;
			} else if (flags & (LEFTRELEASE | LEFTUP)) {
				if (IsPressed && inside) activated = 1;
				IsPressed = false;
			}
			break;
		}

		case RA2MENU_LISTBOX:
		case RA2MENU_LISTVIEW:
			if (flags & LEFTPRESS) {
				int rows = Visible_Rows();
				int count = (int)Items.size();
				if (count > rows && mx >= Area.X + Area.Width - RA2MENU_SCROLL_WIDTH) {
					if (my < Area.Y + Area.Height / 2) {
						if (TopIndex > 0) TopIndex--;
					} else if (TopIndex + rows < count) {
						TopIndex++;
					}
					break;
				}
				int row = TopIndex + (my - Area.Y) / (Font_Height() + 2);
				if (row >= 0 && row < count) {
					Selected = row;
					activated = 1;
				}
			}
			break;

		case RA2MENU_COMBOBOX:
			if (flags & LEFTPRESS) {
				if (IsPressed) {
					int top = Area.Y + Area.Height;
					if (my >= top) {
						int row = (my - top) / (Font_Height() + 2);
						if (row >= 0 && row < (int)Items.size() && row != Selected) {
							Selected = row;
							activated = 1;
						}
					}
					IsPressed = false;
					Height = Area.Height;
				} else if (!Items.empty()) {
					IsPressed = true;
					Height = Area.Height + (Font_Height() + 2) * (int)Items.size();
					VocClass::PlayGlobal(Rule->GUIComboOpenSound, 1.0f, 0x2000);
				}
			} else if (flags & RIGHTPRESS) {
				IsPressed = false;
				Height = Area.Height;
			}
			break;

		case RA2MENU_TRACKBAR:
			if (flags & (LEFTPRESS | LEFTHELD)) {
				if (flags & LEFTPRESS) IsDragging = true;
				if (IsDragging && Area.Width > 0) {
					int range = Maximum - Minimum;
					int value = Minimum + ((mx - Area.X) * range + Area.Width / 2) / Area.Width;
					if (value < Minimum) value = Minimum;
					if (value > Maximum) value = Maximum;
					if (value != Position) {
						Position = value;
						activated = 1;
					}
				}
			} else if (flags & (LEFTRELEASE | LEFTUP)) {
				IsDragging = false;
			}
			break;

		default:
			return false;
	}

	GadgetClass::Action(flags, key, modifier);
	if (activated) {
		key = (KeyNumType)(ID | KN_BUTTON);
	} else if (flags & (LEFTPRESS | RIGHTPRESS)) {
		key = KN_NONE;
	}
	return true;
}

RA2MenuEdit::RA2MenuEdit(int id, wchar_t * text, int max_len, Rect const & rect) :
	EditClass(id, text, max_len, TextPrintType(0), rect.X, rect.Y, rect.Width, rect.Height, ALPHANUMERIC)
{
}

void RA2MenuEdit::Reset_Length(void)
{
	Length = (int)wcslen(String);
}

RA2MenuDialog::RA2MenuDialog(int resource) :
	Draw_Callback(NULL),
	Callback_Data(NULL),
	ResourceID(resource),
	Template(RA2Menu_Find_Template(resource)),
	Band(3),
	BackConvert(NULL),
	BackShape800(NULL),
	BackShape(NULL),
	TopPanel(false),
	ButtonPanel(false),
	MainScreen(false),
	Behind(NULL),
	Gadgets(NULL),
	QuitRequested(false),
	LastKey(0),
	DrawnAppearance(0),
	DrawnTime(0)
{
	if (SDL_getenv("RA2_TRACE_MENU") != NULL) fprintf(stderr, "[menu] dialog %d%s\n", resource, Template == NULL ? " (no template)" : "");
	// A dialog lays itself out for the screen, so a zoomed-out battlefield returns to its size first.
	RA2_Zoom_Suspend();
	static bool images_cached = false;
	OwnerDraw::Initialize();
	if (!images_cached) {
		ODInitMasks();
		ODCacheImages();
		images_cached = true;
	}
	if (Template == NULL) {
		return;
	}

	int width = RA2Menu_DLU_X(Template->Width);
	int height = RA2Menu_DLU_Y(Template->Height);
	Window = Rect((VideoModeWidth - width) / 2, (VideoModeHeight - height) / 2, width, height);
	if (Window.X < 0) Window.X = 0;
	if (Window.Y < 0) Window.Y = 0;

	int type = Template->ID;
	if (Is_Shell_Dialog(type)) {
		Band = 1;
	} else if (Is_Popup_Dialog(type)) {
		Band = 2;
	}

	ButtonPanel = type == 0xbc || type == 0xbd || type == 0x102 || type == 0xc2 || type == 0xc9 || type == 0xbc6;
	TopPanel = ButtonPanel || type == 0x105 || type == 0x6b || type == 0x113;
	MainScreen = type == 0x103 || type == 0xbc7;

	BackShape800 = DAT_00B0FB50;
	if (type == 0x94) {
		BackConvert = FUN_0072DAE0(); BackShape800 = DAT_00B0FA6C; BackShape = DAT_00B0FA6C;
	} else if (type == 0x103 || type == 0xbc6 || type == 0xbc7) {
		BackConvert = FUN_0072D450(); BackShape800 = DAT_00B0FB34; BackShape = DAT_00B0FB34;
	} else if (type == 0x108) {
		BackConvert = FUN_0072D820(); BackShape800 = DAT_00B0FB1C; BackShape = DAT_00B0FB1C;
	} else if (type == 0x6b) {
		BackConvert = FUN_0072D210(); BackShape = DAT_00B0FAB8;
	} else if (type == 0x102 || type == 0xbc || type == 0xbd || type == 0xc2 || type == 0xc9) {
		BackConvert = FUN_0072D030(); BackShape = DAT_00B0FA18;
	} else if (type == 0x113) {
		BackConvert = FUN_0072CE50(); BackShape = DAT_00B0FAAC;
	} else if (type == 0x114) {
		BackConvert = FUN_0072CAB0(); BackShape = DAT_00B0FA60;
	} else if (type == 0x10e || type == 0x11c) {
		BackConvert = FUN_0072C8D0(); BackShape = DAT_00B0F9E8;
	} else if (type == 0x10f || type == 0x11d) {
		BackConvert = FUN_0072C6F0(); BackShape = DAT_00B0FB0C;
	} else if (type == 0xe6 || type == 0xf3 || type == 0xf4) {
		BackConvert = FUN_0072C510(); BackShape = DAT_00B0FA64;
	} else if (type == 0xe7) {
		BackConvert = FUN_0072C330(); BackShape = DAT_00B0FA30;
	} else if (type == 0x116) {
		BackConvert = FUN_0072C150(); BackShape = DAT_00B0FA4C;
	} else if (type == 0x117) {
		BackConvert = FUN_0072BF70(); BackShape = DAT_00B0FA9C;
	} else if (type == 0x112) {
		BackConvert = FUN_0072BD90(); BackShape = DAT_00B0FA98;
	} else if (type == 0x2bc) {
		BackConvert = FUN_0072BBB0(); BackShape = DAT_00B0FB2C;
	} else if (type == 0xd6) {
		BackConvert = FUN_0072B9D0(); BackShape = DAT_00B0FB54;
	} else {
		BackConvert = FUN_0072E280(); BackShape = DAT_00B0FA04;
	}

	if (Band == 2 && AlternateSurface != NULL) {
		Behind = new BSurface(Window.Width, Window.Height, 2);
		Behind->Blit_From(Rect(0, 0, Window.Width, Window.Height), *AlternateSurface, Window, false, true);
	}

	if (Band == 1 && Session.Is_In_Game()) {
		Window = Rect(0, 0, VideoModeWidth, VideoModeHeight);
	}

	Create_Controls();
	Keyboard->Clear();
}

extern GadgetClass * DAT_008B3E94;
extern Rect * DAT_00B0FC48;
extern Rect * DAT_00B0FC20;
extern Rect * DAT_00B0FC24;
extern Rect * DAT_00B0FC28;
extern const int SidebarWidth;

RA2MenuDialog::~RA2MenuDialog(void)
{
	for (unsigned i = 0; i < Controls.size(); i++) {
		RA2MenuControl * control = Controls[i];
		// The gadget under the mouse must not outlive the dialog that owns it.
		if (DAT_008B3E94 == control || (control->Edit != NULL && DAT_008B3E94 == control->Edit)) DAT_008B3E94 = NULL;
		if (control->Edit != NULL) {
			control->Edit->Remove();
		}
		control->Remove();
		delete control;
	}
	Controls.clear();
	delete Behind;
	Keyboard->Clear();
	RA2_Zoom_Resume();
}

// In game, a shell dialog's right column moves onto the sidebar: buttons snap to the side-button
// strip rows and labels centre in the sidebar, as the Win32 build lays them out.
void RA2MenuDialog::Place_In_Game(RA2MenuControlTemplate const & tpl, Rect & rect)
{
	int left = RA2Menu_DLU_X(Template->Width) - SidebarWidth;
	if (RA2Menu_DLU_X(tpl.X) < left) return;
	int top = RA2Menu_DLU_Y(tpl.Y);
	int height = RA2Menu_DLU_Y(tpl.Height);
	if (tpl.Kind == RA2MENU_BUTTON && OwnerDraw::SideButtonShape != NULL && DAT_00B0FC48 != NULL) {
		int w = ((ShapeSet const *)OwnerDraw::SideButtonShape)->Get_Width();
		int h = ((ShapeSet const *)OwnerDraw::SideButtonShape)->Get_Height();
		rect = Rect(Window.Width - 147, (height / 2 - 198 + top) / 44 * h + DAT_00B0FC48->Y, w, h);
	} else {
		rect.X = Window.Width - (SidebarWidth - rect.Width) / 2 - rect.Width;
	}
}

// True for the button a shell dialog keeps on the bottom row of its sidebar: exit, back or cancel.
static bool Is_Sidebar_Back_Button(int type, int id)
{
	switch (type) {
	case 0xe2: return id == 0x3ee;
	case 0x73: case 0x10c: case 0x103: return id == 0x423;
	case 0x108: case 0xbc7: return id == 0x6d1;
	case 0x94: case 0xb6: case 0xa3: case 0xd8: case 0xbbb: case 0xf5: case 0xd5: case 0x2b5:
	case 0xb7: case 0x2b4: case 0x101: case 0x129: case 0xb5: case 0xbba: case 0x100: case 0xb8:
	case 0xd6: case 0x125: case 0x116: case 0x11d: case 0x11c: case 0x113: case 0x109: case 0x10f:
	case 0x114: case 0x10e:
		return id == 0x686;
	case 0x102: case 0x105: case 0x6b: case 0xbb: case 0x117: case 0xbc6: return id == 0x5c0;
	case 0xbc: case 0xbd: case 0xea: case 0xd7: case 0xc2: case 0xc9: case 0x2bc: case 0xe7:
	case 0xe6: case 0xf3: case 0xf4: case 0x122: case 0x112: case 0xfe: case 0xfc:
		return id == 2;
	case 0xd4: return id == 1;
	case 0xfb: return id == 7;
	case 0xff: return id == 0x675;
	}
	return false;
}

// Out of game, a shell dialog's sidebar buttons take the button art's size and sit on the rows of
// the sidebar background, as the Win32 build moves them: nearest row, or the last for exit/back.
void RA2MenuDialog::Place_In_Shell(RA2MenuControlTemplate const & tpl, Rect & rect)
{
	if (tpl.Kind != RA2MENU_BUTTON || (tpl.Style & 0xf) != 0xb) return;
	if (OwnerDraw::SmallButtonAnimShape == NULL || DAT_00B0FC24 == NULL || DAT_00B0FC28 == NULL) return;
	if (RA2Menu_DLU_X(tpl.X) < RA2Menu_DLU_X(Template->Width) - SidebarWidth) return;

	ShapeSet const * shape = (ShapeSet const *)OwnerDraw::SmallButtonAnimShape;
	Rect const & strip = *DAT_00B0FC24;
	if (strip.Height <= 0) return;
	int y;
	if (Is_Sidebar_Back_Button(Template->ID, tpl.ID)) {
		y = strip.Y + ((DAT_00B0FC28->Y - strip.Y) / strip.Height - 1) * strip.Height;
	} else {
		int pos = rect.Y - strip.Y;
		int row = pos / strip.Height;
		int up = abs(strip.Height - pos + row * strip.Height);
		int down = abs(pos - row * strip.Height);
		y = (down < up ? row : row + 1) * strip.Height + strip.Y;
	}
	rect = Rect(Window.X + Window.Width - 156, y, shape->Get_Width(), shape->Get_Height());
}

void RA2MenuDialog::Create_Controls(void)
{
	for (int i = 0; i < Template->Count; i++) {
		RA2MenuControlTemplate const & tpl = Template->Controls[i];
		if (tpl.Text == NULL && tpl.ID == 0) continue;
		Rect rect(Window.X + RA2Menu_DLU_X(tpl.X), Window.Y + RA2Menu_DLU_Y(tpl.Y), RA2Menu_DLU_X(tpl.Width), RA2Menu_DLU_Y(tpl.Height));
		if (Band == 1 && Session.Is_In_Game()) {
			Place_In_Game(tpl, rect);
		} else if (Band == 1) {
			Place_In_Shell(tpl, rect);
		}
		RA2MenuControl * control = new RA2MenuControl(this, tpl, rect);
		Controls.push_back(control);

		if (tpl.Kind == RA2MENU_COMBOBOX) {
			int h = Font_Height() + 4;
			control->Area.Height = h;
			control->Height = h;
		}

		bool takes_input = tpl.Kind == RA2MENU_BUTTON || tpl.Kind == RA2MENU_LISTBOX || tpl.Kind == RA2MENU_LISTVIEW
			|| tpl.Kind == RA2MENU_COMBOBOX || tpl.Kind == RA2MENU_TRACKBAR;
		GadgetClass * gadget = NULL;
		if (tpl.Kind == RA2MENU_EDIT) {
			control->EditBuffer = new wchar_t[256];
			control->EditBuffer[0] = 0;
			control->Edit = new RA2MenuEdit(tpl.ID & RA2MENU_KEY_ID_MASK, control->EditBuffer, 255, rect);
			if (tpl.Style & 0x800) control->Edit->Set_Read_Only(true);
			gadget = control->Edit;
		} else if (takes_input) {
			gadget = control;
		}
		if (gadget != NULL) {
			if (Gadgets == NULL) Gadgets = gadget; else gadget->Add_Tail(*Gadgets);
		}
	}
}

RA2MenuControl * RA2MenuDialog::Control(int id)
{
	for (unsigned i = 0; i < Controls.size(); i++) {
		if (Controls[i]->Template->ID == id) return Controls[i];
	}
	return NULL;
}

void RA2MenuDialog::Set_Text(int id, wchar_t const * text)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	if (control->Edit != NULL) {
		Copy_Wide(control->EditBuffer, text, 256);
		((RA2MenuEdit *)control->Edit)->Reset_Length();
	}
	Copy_Wide(control->Text, text, sizeof(control->Text) / sizeof(control->Text[0]));
}

wchar_t const * RA2MenuDialog::Get_Text(int id)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return L"";
	if (control->Edit != NULL) return control->EditBuffer;
	if (control->Kind == RA2MENU_COMBOBOX) {
		if (control->Selected >= 0 && control->Selected < (int)control->Items.size()) {
			return control->Items[control->Selected].Text;
		}
	}
	return control->Text;
}

void RA2MenuDialog::Enable(int id, bool enable)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	if (enable) {
		control->Enable();
		if (control->Edit) control->Edit->Enable();
	} else {
		control->Disable();
		if (control->Edit) control->Edit->Disable();
	}
}

bool RA2MenuDialog::Is_Enabled(int id)
{
	RA2MenuControl * control = Control(id);
	return control != NULL && control->Is_Enabled();
}

void RA2MenuDialog::Show(int id, bool show)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	control->IsVisible = show;
	if (control->Edit) {
		if (show) control->Edit->Enable(); else control->Edit->Disable();
	}
}

void RA2MenuDialog::Set_Check(int id, bool check)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	int type = control->Style & 0xF;
	if (check && (type == 0x4 || type == 0x9)) {
		int index = 0;
		for (unsigned i = 0; i < Controls.size(); i++) {
			if (Controls[i] == control) index = (int)i;
		}
		int first = index;
		while (first > 0 && !(Controls[first]->Style & RA2MENU_STYLE_GROUP)) first--;
		for (unsigned i = first; i < Controls.size(); i++) {
			if ((int)i > index && (Controls[i]->Style & RA2MENU_STYLE_GROUP)) break;
			int t = Controls[i]->Style & 0xF;
			if (Controls[i]->Kind == RA2MENU_BUTTON && (t == 0x4 || t == 0x9)) Controls[i]->IsChecked = false;
		}
	}
	control->IsChecked = check;
}

bool RA2MenuDialog::Is_Checked(int id)
{
	RA2MenuControl * control = Control(id);
	return control != NULL && control->IsChecked;
}

void RA2MenuDialog::List_Clear(int id)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	control->Items.clear();
	control->Selected = -1;
	control->TopIndex = 0;
}

int RA2MenuDialog::List_Add(int id, wchar_t const * text, intptr_t data)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return -1;
	RA2MenuItem item;
	Copy_Wide(item.Text, text, sizeof(item.Text) / sizeof(item.Text[0]));
	item.Data = data;
	control->Items.push_back(item);
	return (int)control->Items.size() - 1;
}

int RA2MenuDialog::List_Count(int id)
{
	RA2MenuControl * control = Control(id);
	return control ? (int)control->Items.size() : 0;
}

int RA2MenuDialog::List_Get_Sel(int id)
{
	RA2MenuControl * control = Control(id);
	return control ? control->Selected : -1;
}

void RA2MenuDialog::List_Set_Sel(int id, int index)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	if (index < -1 || index >= (int)control->Items.size()) index = -1;
	control->Selected = index;
	if (index >= 0) {
		int rows = control->Visible_Rows();
		if (index < control->TopIndex) control->TopIndex = index;
		if (index >= control->TopIndex + rows) control->TopIndex = index - rows + 1;
	}
}

intptr_t RA2MenuDialog::List_Data(int id, int index)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL || index < 0 || index >= (int)control->Items.size()) return 0;
	return control->Items[index].Data;
}

wchar_t const * RA2MenuDialog::List_Text(int id, int index)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL || index < 0 || index >= (int)control->Items.size()) return L"";
	return control->Items[index].Text;
}

int RA2MenuDialog::List_Find_Data(int id, intptr_t data)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return -1;
	for (unsigned i = 0; i < control->Items.size(); i++) {
		if (control->Items[i].Data == data) return (int)i;
	}
	return -1;
}

void RA2MenuDialog::Slider_Set_Range(int id, int minimum, int maximum)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	control->Minimum = minimum;
	control->Maximum = maximum > minimum ? maximum : minimum;
}

void RA2MenuDialog::Slider_Set_Pos(int id, int position)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL) return;
	if (position < control->Minimum) position = control->Minimum;
	if (position > control->Maximum) position = control->Maximum;
	control->Position = position;
}

int RA2MenuDialog::Slider_Get_Pos(int id)
{
	RA2MenuControl * control = Control(id);
	return control ? control->Position : 0;
}

void RA2MenuDialog::Edit_Set_Limit(int id, int limit)
{
	RA2MenuControl * control = Control(id);
	if (control == NULL || control->Edit == NULL) return;
	if (limit > 255) limit = 255;
	control->Edit->Set_Text(control->EditBuffer, limit);
}

// When a menu last ran, in SDL ticks; 0 before the first.
static Uint32 LastProcess = 0;

// Whether a menu is running now, not covered by a movie or a loading screen.
bool RA2Menu_On_Screen(void)
{
	return LastProcess != 0 && SDL_GetTicks() - LastProcess < 250;
}

// The dialog drawn last; another one has to draw itself again before it is shown.
static RA2MenuDialog const * LastDrawn = NULL;

static void Mix(uint64_t & hash, uint64_t value)
{
	hash = (hash ^ value) * 0x100000001B3ULL;
}

static void Mix_Text(uint64_t & hash, wchar_t const * text)
{
	for (; text != NULL && *text != 0; text++) Mix(hash, (uint64_t)*text);
	Mix(hash, 0);
}

// A number that changes with anything the controls show.
uint64_t RA2MenuDialog::Appearance(void)
{
	uint64_t hash = 0xCBF29CE484222325ULL;
	for (unsigned i = 0; i < Controls.size(); i++) {
		RA2MenuControl & c = *Controls[i];
		Mix(hash, (c.IsVisible ? 1 : 0) | (c.Is_Enabled() ? 2 : 0) | (c.IsHover ? 4 : 0) | (c.IsPressed ? 8 : 0)
			| (c.IsChecked ? 16 : 0) | (c.Edit != NULL && c.Edit->Has_Focus() ? 32 : 0));
		if (!c.IsVisible) continue;
		Mix(hash, (unsigned)c.TextColor);
		Mix(hash, (unsigned)c.Selected);
		Mix(hash, (unsigned)c.TopIndex);
		Mix(hash, (unsigned)c.Minimum);
		Mix(hash, (unsigned)c.Maximum);
		Mix(hash, (unsigned)c.Position);
		Mix_Text(hash, c.Text);
		Mix_Text(hash, c.EditBuffer);
		int count = (int)c.Items.size();
		int first = 0, last = count;
		if (c.Kind != RA2MENU_COMBOBOX) {
			first = c.TopIndex > 0 ? c.TopIndex : 0;
			if (first + c.Visible_Rows() < last) last = first + c.Visible_Rows();
		} else if (!c.IsPressed) {
			first = c.Selected > 0 ? c.Selected : 0;
			if (first + 1 < last) last = first + 1;
		}
		Mix(hash, (unsigned)count);
		for (int k = first; k < last; k++) Mix_Text(hash, c.Items[k].Text);
	}
	return hash;
}

int RA2MenuDialog::Process(void)
{
	if (Template == NULL) {
		return 0;
	}
	// A battle that goes on behind the dialog paints over it and sets the pace itself.
	bool battle = Session.Type != GAME_NORMAL && Session.Type != GAME_SKIRMISH && !Session.NetOpen && !Session.Suspended;
	bool returned = LastProcess == 0 || SDL_GetTicks() - LastProcess > 100;
	LastProcess = SDL_GetTicks();
	if (UI::Updated()) {
		QuitRequested = true;
	}

	// The input lock a finished battle leaves set would drop every click in the shell's menus;
	// the next battle sets its own when it starts.
	if (!Session.Is_In_Game()) UserInputLocked = false;
	KeyNumType key = KN_NONE;
	if (Gadgets != NULL) {
		key = Gadgets->Input();
	} else if (Keyboard->Check()) {
		key = Keyboard->Get();
	}
	LastKey = key;

	// A picture still up to date is only drawn again now and then, more often where the caller
	// draws a part of it.
	uint64_t appearance = Appearance();
	unsigned now = SDL_GetTicks();
	bool hidden = RA2_Runs_Unfocused();
	if (hidden) {
		LastDrawn = NULL;
	} else if (battle || returned || LastDrawn != this || appearance != DrawnAppearance
		|| now - DrawnTime >= (Draw_Callback != NULL ? 100u : 250u)) {
		Render();
		DrawnAppearance = appearance;
		DrawnTime = now;
	}
	if (!battle && key == KN_NONE) SDL_Delay(hidden ? 20 : 5);

	if (key & KN_BUTTON) {
		return key & RA2MENU_KEY_ID_MASK;
	}
	return 0;
}

bool RA2MenuDialog::Was_Clicked(int id)
{
	if ((LastKey & 0xFF) != KN_LMOUSE || (LastKey & KN_RLSE_BIT)) return false;
	RA2MenuControl * control = Control(id);
	return control != NULL && control->IsVisible && Inside(control->Area, Keyboard->MouseQX, Keyboard->MouseQY);
}

void RA2MenuDialog::Draw_Background(Surface & surface)
{
	if (Band == 1) {
		if (Session.Is_In_Game()) {
			FUN_0072F540(&surface, &Window, false);
		} else if (FUN_0072E260()) {
			FUN_0072E450(&surface, &Window, false);
			if (BackConvert != NULL && BackShape800 != NULL && BackShape != NULL) {
				FUN_0072E730(&surface, &Window, BackConvert, BackShape800, BackShape);
			}
			if (TopPanel) FUN_0072E8C0(&surface, &Window);
			if (ButtonPanel) FUN_0072E860(&surface, &Window);
			if (MainScreen) FUN_0072E920(&surface, &Window);
		} else {
			surface.Fill_Rect(Window, 0);
		}
		return;
	}

	if (Band == 2) {
		if (Behind != NULL) {
			surface.Blit_From(Window, *Behind, Rect(0, 0, Window.Width, Window.Height), false, true);
		}
		SHPStruct * shape = DAT_00B0FC80;
		ConvertClass * convert = FUN_0072B030();
		if (Session.Is_In_Game()) {
			int side = Scen->PlayerSideIndex;
			if (side == 0) {
				shape = DAT_00B0FC84; convert = FUN_0072AFF0();
			} else if (side == 1) {
				shape = DAT_00B0FC88; convert = FUN_0072AFF0();
			} else {
				shape = DAT_00B0FC8C; convert = FUN_0072B010();
			}
		}
		if (shape != NULL && convert != NULL) {
			Draw_Shape(surface, *convert, (ShapeSet const *)shape, 0, Point2D(0, 0), Window, SHAPE_WIN_REL);
		} else {
			surface.Fill_Rect(Window, 0);
			OwnerDraw::DrawBeveledBorder(surface, Window, 2, -1);
		}
		return;
	}

	Surface * back = SurfaceCache.GetSurface(DAT_00833654, NULL);
	if (back != NULL) {
		Rect src = Window;
		if (VideoModeWidth > back->Get_Width()) src.X -= (VideoModeWidth - back->Get_Width()) / 2;
		if (VideoModeHeight > back->Get_Height()) src.Y -= (VideoModeHeight - back->Get_Height()) / 2;
		surface.Blit_From(Window, *back, src, false, true);
	} else {
		surface.Fill_Rect(Window, 0);
	}
}

void RA2MenuDialog::Draw_Text(Surface & surface, wchar_t const * text, Rect const & rect, unsigned color, int style)
{
	if (text == NULL || text[0] == 0 || BitFont::Instance == NULL) return;
	LTRBStruct box;
	box.Left = rect.X;
	box.Top = rect.Y;
	box.Right = rect.X + rect.Width;
	box.Bottom = rect.Y + rect.Height;
	OwnerDraw::DrawWideText(&surface, text, &box, BitFont::Instance, color, style, 0xc, 0, 0, 0);
}

static unsigned Disabled_Text_Color(void)
{
	return RGB(DAT_00B0FA94.Get_Red(), DAT_00B0FA94.Get_Green(), DAT_00B0FA94.Get_Blue());
}

void RA2MenuDialog::Draw_Control(Surface & surface, RA2MenuControl & control)
{
	if (!control.IsVisible) return;
	Rect const & r = control.Area;
	bool enabled = control.Is_Enabled();
	unsigned color = enabled ? (unsigned)OwnerDraw::PrimaryTextColor : Disabled_Text_Color();
	int row_h = Font_Height() + 2;

	switch (control.Kind) {
		case RA2MENU_STATIC: {
			int type = control.Style & 0x1F;
			if (type >= 0x4 && type <= 0x9) return;
			int style = 0;
			if (type == 0x1) style |= 1;
			if (type == 0x2) style |= 2;
			if (control.Style & 0x200) style |= 4;
			Draw_Text(surface, control.Text, r, control.TextColor >= 0 ? (unsigned)control.TextColor : color, style);
			break;
		}

		case RA2MENU_BUTTON: {
			int type = control.Style & 0xF;
			if (type == 0x7) {
				OwnerDraw::DrawBeveledBorder(surface, r, 1, -1);
				Draw_Text(surface, control.Text, Rect(r.X + 6, r.Y - row_h / 2, r.Width - 12, row_h), color, 0);
				break;
			}
			if (type == 0x2 || type == 0x3 || type == 0x4 || type == 0x9) {
				int size = row_h - 2;
				Rect box(r.X, r.Y + (r.Height - size) / 2, size, size);
				surface.Fill_Rect(box, 0);
				OwnerDraw::DrawBeveledBorder(surface, box, 1, -1);
				if (control.IsChecked) {
					Rect mark(box.X + 3, box.Y + 3, box.Width - 6, box.Height - 6);
					surface.Fill_Rect(mark, ODColorToHiColor(OwnerDraw::PrimaryTextColor));
				}
				Draw_Text(surface, control.Text, Rect(r.X + size + 4, r.Y, r.Width - size - 4, r.Height), color, 4);
				break;
			}
			ConvertClass * convert = NULL;
			ShapeSet const * shape = NULL;
			int frame = 0;
			if (Band == 1 && Session.Is_In_Game()) {
				convert = OwnerDraw::GetSideButtonConvert();
				shape = (ShapeSet const *)OwnerDraw::SideButtonShape;
				frame = control.IsPressed ? 1 : (control.IsHover && enabled ? 2 : 0);
			} else if (Band == 1) {
				convert = OwnerDraw::GetSmallButtonAnimConvert();
				shape = (ShapeSet const *)OwnerDraw::SmallButtonAnimShape;
				frame = control.IsPressed ? 4 : (control.IsHover && enabled ? 3 : 2);
			} else if (Band == 2) {
				convert = OwnerDraw::GetSideButtonConvert();
				shape = (ShapeSet const *)OwnerDraw::SideButtonShape;
				frame = control.IsPressed ? 1 : (control.IsHover && enabled ? 2 : 0);
			} else {
				convert = FUN_0072B050();
				shape = (ShapeSet const *)OwnerDraw::CloseButtonShape;
				frame = control.IsPressed ? 1 : (control.IsHover && enabled ? 2 : 0);
			}
			if (convert != NULL && shape != NULL) {
				Draw_Shape(surface, *convert, shape, frame, Point2D(r.X, r.Y), surface.Get_Rect(), SHAPE_WIN_REL);
			} else {
				OwnerDraw::DrawBeveledBorder(surface, r, 2, -1);
			}
			Rect text(r.X, r.Y + 1, r.Width - 2, r.Height - 1);
			if (control.IsPressed) {
				text.X += 2;
				text.Y += 4;
			}
			Draw_Text(surface, control.Text, text, color, 5);
			break;
		}

		case RA2MENU_EDIT: {
			surface.Fill_Rect(r, 0);
			OwnerDraw::DrawBeveledBorder(surface, r, 1, -1);
			Draw_Text(surface, control.EditBuffer, Rect(r.X + 3, r.Y, r.Width - 6, r.Height), color, 4);
			if (control.Edit != NULL && control.Edit->Has_Focus() && BitFont::Instance != NULL) {
				int x = r.X + 4 + BitFont::Instance->String_Pixel_Width(control.EditBuffer, 0);
				if (x < r.X + r.Width - 2) {
					surface.Draw_Line(Point2D(x, r.Y + 2), Point2D(x, r.Y + r.Height - 3), ODColorToHiColor(OwnerDraw::CaretColor));
				}
			}
			break;
		}

		case RA2MENU_LISTBOX:
		case RA2MENU_LISTVIEW: {
			OwnerDraw::DrawBeveledBorder(surface, r, 1, -1);
			int rows = control.Visible_Rows();
			int count = (int)control.Items.size();
			int width = r.Width - (count > rows ? RA2MENU_SCROLL_WIDTH : 0);
			for (int i = 0; i < rows && control.TopIndex + i < count; i++) {
				int index = control.TopIndex + i;
				Rect row(r.X + 1, r.Y + i * row_h, width - 2, row_h);
				if (index == control.Selected) {
					ODFillRectTrans(&row, &surface, (unsigned short)ODColorToHiColor(OwnerDraw::ListSelectionFillColor), 128);
				}
				Draw_Text(surface, control.Items[index].Text, Rect(row.X + 2, row.Y, row.Width - 4, row.Height), color, 4);
			}
			if (count > rows) {
				Rect bar(r.X + r.Width - RA2MENU_SCROLL_WIDTH, r.Y, RA2MENU_SCROLL_WIDTH, r.Height);
				OwnerDraw::DrawBeveledBorder(surface, bar, 1, -1);
				int thumb_h = r.Height * rows / count;
				if (thumb_h < 6) thumb_h = 6;
				int thumb_y = r.Y + (r.Height - thumb_h) * control.TopIndex / (count - rows);
				surface.Fill_Rect(Rect(bar.X + 2, thumb_y, bar.Width - 4, thumb_h), ODColorToHiColor(OwnerDraw::BevelLightColor));
			}
			break;
		}

		case RA2MENU_COMBOBOX: {
			surface.Fill_Rect(r, 0);
			OwnerDraw::DrawBeveledBorder(surface, r, 1, -1);
			wchar_t const * text = L"";
			if (control.Selected >= 0 && control.Selected < (int)control.Items.size()) {
				text = control.Items[control.Selected].Text;
			}
			Draw_Text(surface, text, Rect(r.X + 3, r.Y, r.Width - 16, r.Height), color, 4);
			Draw_Text(surface, L"v", Rect(r.X + r.Width - 12, r.Y, 10, r.Height), color, 5);
			break;
		}

		case RA2MENU_TRACKBAR: {
			int mid = r.Y + r.Height / 2;
			OwnerDraw::DrawBeveledBorder(surface, Rect(r.X, mid - 2, r.Width, 4), 1, -1);
			int range = control.Maximum - control.Minimum;
			int x = r.X + (range > 0 ? (control.Position - control.Minimum) * r.Width / range : 0);
			Rect thumb(x - 3, r.Y + 1, 7, r.Height - 2);
			surface.Fill_Rect(thumb, ODColorToHiColor(enabled ? OwnerDraw::BevelLightColor : OwnerDraw::BevelShadowColor));
			OwnerDraw::DrawBeveledBorder(surface, thumb, 1, -1);
			// The skirmish and network screens have no label beside the game speed.
			if (control.ID == 0x529 && Control(0x671) == NULL) {
				wchar_t const * name = RA2_Speed_Name(control.Position, control.Maximum < RA2_SPEED_STEPS);
				Draw_Text(surface, name, Rect(r.X + r.Width + 10, r.Y, 80, r.Height), OwnerDraw::PrimaryTextColor, 4);
			}
			break;
		}

		case RA2MENU_PROGRESS: {
			OwnerDraw::DrawBeveledBorder(surface, r, 1, -1);
			int range = control.Maximum - control.Minimum;
			int w = range > 0 ? (control.Position - control.Minimum) * (r.Width - 2) / range : 0;
			if (w > 0) {
				surface.Fill_Rect(Rect(r.X + 1, r.Y + 1, w, r.Height - 2), ODColorToHiColor(OwnerDraw::ListSelectionFillColor));
			}
			break;
		}

		case RA2MENU_HOTKEY:
			surface.Fill_Rect(r, 0);
			OwnerDraw::DrawBeveledBorder(surface, r, 1, -1);
			Draw_Text(surface, control.Text, Rect(r.X + 4, r.Y, r.Width - 8, r.Height), color, 4);
			break;

		default:
			Draw_Text(surface, control.Text, r, color, 0);
			break;
	}
}

void RA2MenuDialog::Render(void)
{
	Surface * surface = AlternateSurface;
	if (surface == NULL || Template == NULL) {
		return;
	}
	LastDrawn = this;
	Draw_Background(*surface);
	if (Draw_Callback != NULL) {
		Draw_Callback(*this, *surface, Callback_Data);
	}
	RA2MenuControl * open_combo = NULL;
	for (unsigned i = 0; i < Controls.size(); i++) {
		Draw_Control(*surface, *Controls[i]);
		if (Controls[i]->Kind == RA2MENU_COMBOBOX && Controls[i]->IsPressed && Controls[i]->IsVisible) {
			open_combo = Controls[i];
		}
	}
	if (open_combo != NULL) {
		int row_h = Font_Height() + 2;
		Rect const & r = open_combo->Area;
		Rect drop(r.X, r.Y + r.Height, r.Width, row_h * (int)open_combo->Items.size());
		surface->Fill_Rect(drop, 0);
		OwnerDraw::DrawBeveledBorder(*surface, drop, 1, -1);
		for (unsigned i = 0; i < open_combo->Items.size(); i++) {
			Rect row(drop.X + 1, drop.Y + (int)i * row_h, drop.Width - 2, row_h);
			if ((int)i == open_combo->Selected) {
				ODFillRectTrans(&row, surface, (unsigned short)ODColorToHiColor(OwnerDraw::ListSelectionFillColor), 128);
			}
			Draw_Text(*surface, open_combo->Items[i].Text, Rect(row.X + 2, row.Y, row.Width - 4, row.Height), OwnerDraw::PrimaryTextColor, 4);
		}
	}
	if (VisibleSurface != NULL && VisibleSurface != surface) {
		VisibleSurface->Blit_From(Window, *surface, Window, false, true);
	}
}
