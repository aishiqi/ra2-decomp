// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright 2026 ra2-decomp contributors
// Copyright 2025 Electronic Arts Inc.; 2026 OpenTS contributors
// Derived from Electronic Arts source code; EA's GPL Section 7 terms apply (COPYING.md).

#include "menu_dialog.h"

#include "campaign.h"
#include "ccfile.h"
#include "cd.h"
#include "globals.h"
#include "house.h"
#include "houstype.h"
#include "loaddlg.h"
#include "msgbox.h"
#include "rawfile.h"
#include "scenario.h"
#include "session.h"
#include "stringtable.h"
#include "wwmous.h"
#include "_xmouse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned Disk_Space_Available(void);
wchar_t * wcstrim(wchar_t * buffer);

static wchar_t const * Text(char const * label)
{
	return StringTable::LoadString(label, NULL, __FILE__, __LINE__);
}

bool LoadOptionsClass::Dialog(void)
{
	int resource = 0;
	int list = 0;
	int button = 0;
	wchar_t buffer[256];

	switch (Style) {
		case LOAD:
			resource = 0xB7;
			list = 0x525;
			button = 0x40F;
			break;
		case SAVE:
			if (Disk_Space_Available() < MinSpaceRequired) {
				WWMessageBox().Process(Text("TXT_DISKFULL"), Text("TXT_OK"), NULL, NULL);
				return false;
			}
			resource = 0x2B4;
			list = 0x527;
			button = 0x6C7;
			break;
		case WWDELETE:
			resource = 0x2B5;
			list = 0x528;
			button = 0x6C8;
			break;
		default:
			return false;
	}

	RA2MenuDialog dialog(resource);
	if (!dialog.Is_Valid()) {
		return false;
	}

	switch (Style) {
		case LOAD: dialog.Set_Text(0x694, GetUIString_Load()); break;
		case SAVE: dialog.Set_Text(0x694, GetUIString_Save()); break;
		default: dialog.Set_Text(0x694, GetUIString_Delete()); break;
	}
	if (Style == SAVE) {
		dialog.Edit_Set_Limit(0x526, 79);
		dialog.Set_Text(0x526, Description);
	}
	if (!Session.Is_In_Game()) {
		dialog.Show(0x40C, false);
	}

	Clear_List();
	if (Style == SAVE) {
		FileEntryClass * fdata = new FileEntryClass;
		swprintf(fdata->Descr, Text("TXT_EMPTY_SLOT"));
		if (PlayerPtr != NULL) {
			fdata->Scenario = Scen->Scenario;
			fdata->House = Scen->PlayerHouse;
			fdata->Num = Scen->Campaign;
			wcscpy(fdata->PlayerName, PlayerPtr->Class->UIName);
		} else {
			fdata->Scenario = 0;
			fdata->House = (HousesType)Session.House;
			fdata->Num = -1;
			swprintf(fdata->PlayerName, L"%s", Narrow_To_Wide(Session.Handle));
		}
		SYSTEMTIME time;
		GetSystemTime(&time);
		SystemTimeToFileTime(&time, &fdata->DateTime);
		fdata->Type = Session.Type;
		fdata->Valid = false;
		Files.Add(fdata);
	}

	char pattern[128];
	sprintf(pattern, "*.%3s", Extension);
	WIN32_FIND_DATAA ff;
	HANDLE find = FindFirstFile(pattern, &ff);
	if (find != INVALID_HANDLE_VALUE) {
		FileEntryClass * fdata = NULL;
		do {
			if ((ff.dwFileAttributes & (FILE_ATTRIBUTE_TEMPORARY|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_HIDDEN)) == 0) {
				if (fdata == NULL) {
					fdata = new FileEntryClass;
				}
				if (Read_File(fdata, &ff) == true) {
					Files.Add(fdata);
					fdata = NULL;
				}
			}
		} while (FindNextFile(find, &ff));
		delete fdata;
		FindClose(find);
	}

	if (Files.Count() > 0) {
		qsort((void *)(&Files[0]), Files.Count(), sizeof(FileEntryClass *), LoadOptionsClass::Compare);
		for (int i = 0; i < Files.Count(); i++) {
			FileEntryClass * fdata = Files[i];
			if (fdata->Old) continue;
			wchar_t row[256];
			wchar_t stamp[64] = L"";
			if (fdata->DateTime.dwHighDateTime != (DWORD)-1 && fdata->DateTime.dwLowDateTime != (DWORD)-1) {
				FILETIME local;
				SYSTEMTIME time;
				FileTimeToLocalFileTime(&fdata->DateTime, &local);
				FileTimeToSystemTime(&local, &time);
				swprintf(stamp, L"%04d-%02d-%02d %02d:%02d", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);
			}
			swprintf(row, L"%s%s   %s", fdata->Type != GAME_NORMAL ? L"* " : L"", fdata->Descr, stamp);
			dialog.List_Add(list, row, (intptr_t)fdata);
		}
		if (Style == LOAD) {
			for (int i = 0; i < dialog.List_Count(list); i++) {
				FileEntryClass * fdata = (FileEntryClass *)dialog.List_Data(list, i);
				if (fdata->Valid) {
					dialog.List_Set_Sel(list, i);
					break;
				}
			}
		} else {
			dialog.List_Set_Sel(list, 0);
		}
	}
	dialog.Enable(button, dialog.List_Count(list) > 0);

	State = STATE_PENDING;
	do {
		while (State == STATE_PENDING) {
			int id = dialog.Process();
			if (dialog.Quit_Requested()) {
				State = STATE_CLOSE;
				break;
			}
			if (Callback) {
				Callback();
			}
			if (id == 0x686) {
				State = STATE_CLOSE;
			} else if (id == button) {
				State = (LoadDialogState)button;
			} else if (id == list && Style == SAVE) {
				int row = dialog.List_Get_Sel(list);
				if (row >= 0) {
					FileEntryClass * fdata = (FileEntryClass *)dialog.List_Data(list, row);
					if (!fdata->Valid || fdata->Old) {
						if (Description != NULL) dialog.Set_Text(0x526, Description);
					} else {
						dialog.Set_Text(0x526, fdata->Descr);
					}
				}
			}
		}

		if (State != (LoadDialogState)button) {
			break;
		}

		int row = dialog.List_Get_Sel(list);
		if (row < 0) {
			State = STATE_PENDING;
			continue;
		}
		FileEntryClass * entry = (FileEntryClass *)dialog.List_Data(list, row);

		switch (Style) {
			case LOAD:
				if (!entry->Old) {
					DiskID old_disk = CD::Get_Current_Disk(60);
					CD::Set_Required_Disk(entry->Num == -1 ? DISK_ANY : (DiskID)Campaigns[entry->Num]->CDNumber);
					if (!CD::Force_Available()) {
						CD::Set_Required_Disk(old_disk);
						State = STATE_PENDING;
					} else if (!Load_File(entry->Filename)) {
						WWMessageBox().Process(Text("TXT_ERROR_LOADING_GAME"), Text("TXT_OK"), NULL, NULL);
						State = STATE_PENDING;
					}
				}
				break;

			case SAVE: {
				wcsncpy(buffer, dialog.Get_Text(0x526), 80);
				buffer[79] = 0;
				wcstrim(buffer);
				if (wcslen(buffer) == 0) {
					WWMessageBox().Process(Text("TXT_MUSTENTER_DESCRIPTION"), Text("TXT_OK"), NULL, NULL);
					State = STATE_PENDING;
					break;
				}
				char filename[256];
				if (entry && entry->Valid) {
					strcpy(filename, entry->Filename);
				} else {
					Pick_Filename(filename);
				}
				bool exists = RawFileClass(filename).Is_Available() == true;
				if (exists && WWMessageBox().Process(Text("TXT_CONFIRM_SAVE"), Text("TXT_YES"), Text("TXT_NO"), NULL)) {
					State = STATE_PENDING;
				} else if (!Save_File(filename, buffer)) {
					WWMessageBox().Process(Text("TXT_ERROR_SAVING_GAME"), Text("TXT_OK"), NULL, NULL);
					State = STATE_PENDING;
				} else {
					WWMessageBox().Process(GetUIString_GameSaved(), Text("TXT_OK"), NULL, NULL);
				}
				break;
			}

			case WWDELETE:
				swprintf(buffer, L"%s\n\n%s", Text("TXT_DELETE_FILE_QUERY"), entry->Descr);
				if (!WWMessageBox().Process(buffer, Text("TXT_YES"), Text("TXT_NO"), NULL)) {
					Delete_File(entry->Filename);
					std::vector<RA2MenuItem> & items = dialog.Control(list)->Items;
					items.erase(items.begin() + row);
					dialog.List_Set_Sel(list, 0);
					if (dialog.List_Count(list) > 0) {
						State = STATE_PENDING;
					}
				} else {
					State = STATE_PENDING;
				}
				break;

			default:
				break;
		}
	} while (State == STATE_PENDING);

	Clear_List();
	return State == (LoadDialogState)0x40F;
}
