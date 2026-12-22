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
#include <vector>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if TARGET_OS_IOS
#include <copyfile.h>
#include <dirent.h>
#include <sys/stat.h>
#endif

bool RA2_Skirmish_Argument(char const * arg);
bool RA2_Lan_Argument(char const * arg);
bool RA2_Internet_Argument(char const * arg);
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

#if TARGET_OS_IOS
// The game's folder: RA2_GAME_DIR, else the app's Documents folder, which Finder can fill.
static void Enter_Game_Folder(void)
{
	char const * dir = SDL_getenv("RA2_GAME_DIR");
	std::string documents;
	if (dir == NULL || dir[0] == 0) {
		char const * home = SDL_getenv("HOME");
		documents = std::string(home != NULL ? home : ".") + "/Documents";
		dir = documents.c_str();
	}
	if (chdir(dir) != 0) fprintf(stderr, "[main] cannot enter the game folder %s\n", dir);
	else fprintf(stderr, "[main] game folder %s\n", dir);
}

static bool Exists(std::string const & path)
{
	struct stat info;
	return stat(path.c_str(), &info) == 0;
}

// The game data inside the app, or empty when the app carries none.
static std::string Bundled_Game(void)
{
	char * base = SDL_GetBasePath();
	std::string dir = base != NULL ? std::string(base) + "Game" : std::string();
	SDL_free(base);
	return !dir.empty() && Exists(dir + "/Assets") ? dir : std::string();
}

// Copies the app's game files, all but its archives, into the game folder where they are missing,
// so the game can write its settings and saves beside them.
static void Seed_Game_Folder(std::string const & bundled)
{
	DIR * dir = opendir(bundled.c_str());
	if (dir == NULL) return;
	while (struct dirent * e = readdir(dir)) {
		std::string name = e->d_name;
		if (name[0] == '.' || name == "Assets" || name == "arguments.txt" || Exists(name)) continue;
		std::string from = bundled + "/" + name;
		if (copyfile(from.c_str(), name.c_str(), NULL, COPYFILE_ALL | COPYFILE_RECURSIVE) != 0) {
			fprintf(stderr, "[main] cannot copy %s\n", from.c_str());
		}
	}
	closedir(dir);
}

// Words of arguments.txt in the game folder, for launches that pass no arguments.
static void Read_Argument_File(std::vector<std::string> & words)
{
	FILE * file = fopen("arguments.txt", "r");
	if (file == NULL) return;
	char word[1024];
	while (fscanf(file, "%1023s", word) == 1) words.push_back(word);
	fclose(file);
}

static bool Has_Argument(std::vector<std::string> const & words, char const * prefix)
{
	for (size_t i = 0; i < words.size(); i++) {
		if (strncmp(words[i].c_str(), prefix, strlen(prefix)) == 0) return true;
	}
	return false;
}

// Fills in a landscape game size matching the screen, 608 pixels tall or 768 on an iPad, a 2x
// drawing scale, and colour conversion on the GPU unless --no-gpu is given.
// The game returns to its 800x600 menus only from a size differing from it in both dimensions.
static void Add_Phone_Defaults(std::vector<std::string> & words)
{
	if (!Has_Argument(words, "--resolution=")) {
		SDL_Rect bounds;
		if (SDL_GetDisplayBounds(0, &bounds) == 0 && bounds.w > 0 && bounds.h > 0) {
			int longer = bounds.w > bounds.h ? bounds.w : bounds.h;
			int shorter = bounds.w > bounds.h ? bounds.h : bounds.w;
			int height = shorter >= 700 ? 768 : 608;
			int width = (height * longer / shorter) & ~3;
			if (width < 808) width = 808;
			words.push_back("--resolution=" + std::to_string(width) + "x" + std::to_string(height));
		}
	}
	if (!Has_Argument(words, "--high_dpi_scale=")) words.push_back("--high_dpi_scale=2");
	if (!Has_Argument(words, "--no-gpu")) words.push_back("--gpu");
}
#endif

static int Run_Game(int argc, char ** argv)
{
	SDL_SetMainReady();
#if TARGET_OS_IOS
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
	SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");
	Enter_Game_Folder();
#endif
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
	std::vector<std::string> words(argv + (argc > 0 ? 1 : 0), argv + (argc > 0 ? argc : 0));
#if TARGET_OS_IOS
	if (words.empty()) Read_Argument_File(words);
	Add_Phone_Defaults(words);
	// Without archives of its own the game folder takes the app's.
	std::string bundled = Exists("Assets") ? std::string() : Bundled_Game();
	std::string bundled_assets = bundled.empty() ? std::string() : bundled + "/Assets";
	if (!bundled.empty()) {
		Seed_Game_Folder(bundled);
		fprintf(stderr, "[main] game data from the app\n");
	}
#endif
	std::vector<char *> args;
	for (size_t i = 0; i < words.size(); i++) args.push_back(&words[i][0]);
	for (size_t i = 0; i < args.size(); i++) {
		char * arg = args[i];
		if (strcmp(arg, "--assets") == 0) {
			assets = "Assets";
			continue;
		}
		if (strncmp(arg, "--assets=", 9) == 0) {
			assets = arg + 9;
			continue;
		}
		if (RA2_Skirmish_Argument(arg)) continue;
		if (RA2_Lan_Argument(arg)) continue;
		if (RA2_Internet_Argument(arg)) continue;
		if (RA2_Replay_Argument(arg)) continue;
		if (RA2_HiDPI_Argument(arg)) continue;
		if (RA2_Video_Fps_Argument(arg)) continue;
		if (!line.empty()) line += ' ';
		line += arg;
	}
#if TARGET_OS_IOS
	if (!bundled_assets.empty() && (assets == NULL || strcmp(assets, "Assets") == 0)) assets = bundled_assets.c_str();
#endif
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

int main(int argc, char ** argv)
{
	int result = Run_Game(argc, argv);
#if TARGET_OS_IOS
	// SDL keeps an iOS app open, with nothing to show, when its main function returns.
	exit(result);
#endif
	return result;
}
