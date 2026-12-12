#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-light-fx", "en-US")

extern struct obs_source_info light_fx_filter_info;

MODULE_EXPORT const char *obs_module_description(void)
{
    return "Virtual 2D and depth-aware lighting effects for OBS Studio sources.";
}

bool obs_module_load(void)
{
#ifdef PLUGIN_BUILD_VERSION
    blog(LOG_INFO, "[Light FX] loaded version %s", PLUGIN_BUILD_VERSION);
#else
    blog(LOG_INFO, "[Light FX] loaded version unknown");
#endif
    obs_register_source(&light_fx_filter_info);
    return true;
}

void obs_module_unload(void)
{
}
