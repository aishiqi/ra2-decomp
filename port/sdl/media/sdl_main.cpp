// SPDX-License-Identifier: MIT
// Process entry of the SDL build: joins the arguments into a Windows-style command line and
// enters the game's own WinMain.

#include "ra2_sdl.h"
#include "asset_folder.h"
#include "media/sdl_hidpi.h"
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <string>

bool RA2_Skirmish_Argument(char const * arg);
bool RA2_Video_Fps_Argument(char const * arg);
bool RA2_Replay_Argument(char const * arg);
int CALLBACK WinMain(HINSTANCE instance, HINSTANCE, char * command_line, int command_show);

static struct HINSTANCE__ ProcessInstance;

extern "C" void RA2_Inspect_Start(void);

// Ctrl+C in the terminal ends the game at once; the game itself ignores a close request in battle.
static void Interrupted(int)
{
	static char const message[] = "\n[main] interrupted\n";
	write(STDERR_FILENO, message, sizeof(message) - 1);
	_exit(130);
}

int main(int argc, char ** argv)
{
	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_EVENTS) != 0) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Yuri's Revenge", SDL_GetError(), NULL);
		return 1;
	}
	// Installed after SDL_Init, which would otherwise turn Ctrl+C into a close request.
	signal(SIGINT, Interrupted);
	RA2_Inspect_Start();

	// --assets[=DIR] (or RA2_ASSETS=DIR) reads the game's archives from an extracted folder.
	char const * assets = SDL_getenv("RA2_ASSETS");
	std::string line;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--assets") == 0) {
			assets = "Assets";
			continue;
		}
		if (strncmp(argv[i], "--assets=", 9) == 0) {
			assets = argv[i] + 9;
			continue;
		}
		if (RA2_Skirmish_Argument(argv[i])) continue;
		if (RA2_Replay_Argument(argv[i])) continue;
		if (RA2_HiDPI_Argument(argv[i])) continue;
		if (RA2_Video_Fps_Argument(argv[i])) continue;
		if (!line.empty()) line += ' ';
		line += argv[i];
	}
	RA2_HiDPI_Configure();
	if (assets != NULL && assets[0] != 0 && !RA2_Assets_Load(assets)) {
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Yuri's Revenge", "The asset folder could not be read; see the terminal.", NULL);
		return 1;
	}
	char * command_line = new char[line.size() + 1];
	memcpy(command_line, line.c_str(), line.size() + 1);

	int result = WinMain(&ProcessInstance, NULL, command_line, SW_SHOWNORMAL);

	delete [] command_line;
	SDL_Quit();
	return result;
}
