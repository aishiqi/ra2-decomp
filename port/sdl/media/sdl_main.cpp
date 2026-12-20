// SPDX-License-Identifier: MIT
// Process entry of the SDL build: joins the arguments into a Windows-style command line and
// enters the game's own WinMain.

#include "ra2_sdl.h"
#include <string.h>
#include <string>

bool RA2_Skirmish_Argument(char const * arg);
int CALLBACK WinMain(HINSTANCE instance, HINSTANCE, char * command_line, int command_show);

static struct HINSTANCE__ ProcessInstance;

extern "C" void RA2_Inspect_Start(void);

int main(int argc, char ** argv)
{
	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_EVENTS) != 0) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Yuri's Revenge", SDL_GetError(), NULL);
		return 1;
	}
	RA2_Inspect_Start();

	std::string line;
	for (int i = 1; i < argc; i++) {
		if (RA2_Skirmish_Argument(argv[i])) continue;
		if (!line.empty()) line += ' ';
		line += argv[i];
	}
	char * command_line = new char[line.size() + 1];
	memcpy(command_line, line.c_str(), line.size() + 1);

	int result = WinMain(&ProcessInstance, NULL, command_line, SW_SHOWNORMAL);

	delete [] command_line;
	SDL_Quit();
	return result;
}
