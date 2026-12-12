#include <obs-module.h>
#include <graphics/graphics.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-light-fx", "en-US")

extern struct obs_source_info light_fx_filter_info;
extern const char *light_fx_get_name(void *);
extern void *light_fx_create(obs_data_t *, obs_source_t *);
extern void light_fx_destroy(void *);
extern void light_fx_update(void *, obs_data_t *);
extern obs_properties_t *light_fx_properties(void *);
extern void light_fx_defaults(obs_data_t *);
extern void light_fx_render(void *, gs_effect_t *);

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
    light_fx_filter_info.id = "light_fx_filter";
    light_fx_filter_info.type = OBS_SOURCE_TYPE_FILTER;
    light_fx_filter_info.output_flags = OBS_SOURCE_VIDEO;
    light_fx_filter_info.get_name = light_fx_get_name;
    light_fx_filter_info.create = light_fx_create;
    light_fx_filter_info.destroy = light_fx_destroy;
    light_fx_filter_info.update = light_fx_update;
    light_fx_filter_info.get_defaults = light_fx_defaults;
    light_fx_filter_info.get_properties = light_fx_properties;
    light_fx_filter_info.video_render = light_fx_render;
    obs_register_source(&light_fx_filter_info);
    return true;
}

void obs_module_unload(void)
{
}
