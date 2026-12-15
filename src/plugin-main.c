#include <obs-module.h>
#include <plugin-support.h>
#include "slide-deck-dock.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "en-US")

bool obs_module_load(void)
{
	slide_deck_dock_init();
	obs_log(LOG_INFO, "plugin loaded successfully (version %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	slide_deck_dock_destroy();
	obs_log(LOG_INFO, "plugin unloaded");
}
