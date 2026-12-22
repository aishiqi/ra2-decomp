// SPDX-License-Identifier: MIT
// Shell dialogs of the SDL build: the game's dialog templates laid out in pixels, drawn with the
// game's surfaces, shapes and fonts, and driven by the game's keyboard and mouse classes.
#pragma once

#include "always.h"
#include "control.h"
#include "edit.h"
#include "rect.h"

#include <stdint.h>
#include <vector>

class Surface;
class BSurface;
class ConvertClass;
struct SHPStruct;

enum RA2MenuControlKind {
	RA2MENU_BUTTON,
	RA2MENU_STATIC,
	RA2MENU_EDIT,
	RA2MENU_LISTBOX,
	RA2MENU_COMBOBOX,
	RA2MENU_TRACKBAR,
	RA2MENU_LISTVIEW,
	RA2MENU_TAB,
	RA2MENU_PROGRESS,
	RA2MENU_SCROLLBAR,
	RA2MENU_HOTKEY
};

struct RA2MenuControlTemplate {
	char const * Text;
	int ID;
	RA2MenuControlKind Kind;
	unsigned Style;
	unsigned ExStyle;
	short X, Y, Width, Height;
};

struct RA2MenuDialogTemplate {
	int ID;
	short Width, Height;
	unsigned Style;
	int Count;
	RA2MenuControlTemplate const * Controls;
};

// Returns the template of a dialog resource, or NULL.
RA2MenuDialogTemplate const * RA2Menu_Find_Template(int resource);

// Converts dialog units to pixels as the game's dialog font (MS Sans Serif 8) does.
int RA2Menu_DLU_X(int units);
int RA2Menu_DLU_Y(int units);

class RA2MenuDialog;

struct RA2MenuItem {
	wchar_t Text[128];
	intptr_t Data;
};

// One control of a dialog; receives input as a game gadget and is drawn by its dialog.
class RA2MenuControl : public ControlClass {
		typedef ControlClass BASECLASS;
	public:
		RA2MenuControl(RA2MenuDialog * dialog, RA2MenuControlTemplate const & tpl, Rect const & rect);
		virtual ~RA2MenuControl(void) override;

		virtual int Draw_Me(int forced = false) override { return GadgetClass::Draw_Me(forced); }
		virtual void OnMouseEnter(void) override { IsHover = true; }
		virtual void OnMouseLeave(void) override { IsHover = false; }

		RA2MenuDialog * Dialog;
		RA2MenuControlTemplate const * Template;
		RA2MenuControlKind Kind;
		unsigned Style;
		Rect Area;
		bool IsVisible;
		bool IsHover;
		bool IsPressed;
		bool IsChecked;
		wchar_t Text[512];
		// Colour of a static control's text, or -1 for the dialog's own.
		int TextColor;

		std::vector<RA2MenuItem> Items;
		int Selected;
		int TopIndex;
		int Minimum;
		int Maximum;
		int Position;
		bool IsDragging;
		wchar_t * EditBuffer;
		EditClass * Edit;

		int Visible_Rows(void) const;

	protected:
		virtual int Action(unsigned flags, KeyNumType & key, int modifier) override;
};

// The game's edit gadget with the shell's look; text entry follows EditClass.
class RA2MenuEdit : public EditClass {
		typedef EditClass BASECLASS;
	public:
		RA2MenuEdit(int id, wchar_t * text, int max_len, Rect const & rect);
		virtual int Draw_Me(int forced = false) override { return GadgetClass::Draw_Me(forced); }
		int Length_Of(void) const { return Length; }
		void Reset_Length(void);
};

class RA2MenuDialog {
	public:
		RA2MenuDialog(int resource);
		~RA2MenuDialog(void);

		bool Is_Valid(void) const { return Template != NULL; }
		int Resource(void) const { return ResourceID; }
		Rect const & Area(void) const { return Window; }

		RA2MenuControl * Control(int id);

		void Set_Text(int id, wchar_t const * text);
		wchar_t const * Get_Text(int id);
		void Enable(int id, bool enable);
		bool Is_Enabled(int id);
		void Show(int id, bool show);
		void Set_Check(int id, bool check);
		bool Is_Checked(int id);

		void List_Clear(int id);
		int List_Add(int id, wchar_t const * text, intptr_t data = 0);
		int List_Count(int id);
		int List_Get_Sel(int id);
		void List_Set_Sel(int id, int index);
		intptr_t List_Data(int id, int index);
		wchar_t const * List_Text(int id, int index);
		int List_Find_Data(int id, intptr_t data);

		void Slider_Set_Range(int id, int minimum, int maximum);
		void Slider_Set_Pos(int id, int position);
		int Slider_Get_Pos(int id);

		void Edit_Set_Limit(int id, int limit);

		// Runs one frame: game services, input, drawing. Returns the ID of the control that
		// was activated (button press, list or combo change, slider move), else 0.
		int Process(void);

		// True once the game asked to quit while the dialog ran.
		bool Quit_Requested(void) const { return QuitRequested; }
		int Last_Key(void) const { return LastKey; }

		// True when the last frame's left click landed on the control, of any kind.
		bool Was_Clicked(int id);

		// Draws the dialog into the game's back surface and shows it.
		void Render(void);

		// Frame drawn under the controls, after the background; NULL draws nothing.
		void (*Draw_Callback)(RA2MenuDialog & dialog, Surface & surface, void * data);
		void * Callback_Data;

	private:
		void Create_Controls(void);
		uint64_t Appearance(void);
		void Place_In_Game(RA2MenuControlTemplate const & tpl, Rect & rect);
		void Place_In_Shell(RA2MenuControlTemplate const & tpl, Rect & rect);
		void Draw_Background(Surface & surface);
		void Draw_Control(Surface & surface, RA2MenuControl & control);
		void Draw_Text(Surface & surface, wchar_t const * text, Rect const & rect, unsigned color, int style);

		int ResourceID;
		RA2MenuDialogTemplate const * Template;
		Rect Window;
		int Band;
		ConvertClass * BackConvert;
		SHPStruct * BackShape800;
		SHPStruct * BackShape;
		bool TopPanel;
		bool ButtonPanel;
		bool MainScreen;
		BSurface * Behind;
		GadgetClass * Gadgets;
		std::vector<RA2MenuControl *> Controls;
		bool QuitRequested;
		int LastKey;
		// What the last drawing showed and when it was made, in SDL ticks.
		uint64_t DrawnAppearance;
		unsigned DrawnTime;
};
