#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>

struct light_fx_filter {
    obs_source_t *context = nullptr;
    gs_effect_t *effect = nullptr;
};

static const char *light_fx_get_name(void *)
{
    return obs_module_text("LightFX.Name");
}

static void light_fx_update(void *data, obs_data_t *)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter)
        return;
}

static void *light_fx_create(obs_data_t *settings, obs_source_t *source)
{
    auto *filter = new light_fx_filter;
    filter->context = source;
    obs_enter_graphics();
    filter->effect = gs_effect_create_from_file(
        obs_module_file("effects/light-fx.effect"), nullptr);
    obs_leave_graphics();

    if (!filter->effect) {
        blog(LOG_ERROR, "[Light FX] Failed to load light-fx.effect");
        delete filter;
        return nullptr;
    }

    light_fx_update(filter, settings);
    return filter;
}

static void light_fx_destroy(void *data)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter)
        return;

    obs_enter_graphics();
    gs_effect_destroy(filter->effect);
    obs_leave_graphics();
    delete filter;
}

static void light_fx_render(void *data, gs_effect_t *)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter || !filter->effect)
        return;

    if (!obs_source_process_filter_begin(filter->context, GS_RGBA,
                                         OBS_ALLOW_DIRECT_RENDERING))
        return;

    obs_source_process_filter_end(filter->context, filter->effect, 0, 0);
}

static obs_properties_t *light_fx_properties(void *)
{
    obs_properties_t *props = obs_properties_create();
    obs_properties_add_text(props, "about",
        obs_module_text("LightFX.Initializing"), OBS_TEXT_INFO);
    return props;
}

static void light_fx_defaults(obs_data_t *settings)
{
    UNUSED_PARAMETER(settings);
}

struct obs_source_info light_fx_filter_info = {
    .id = "light_fx_filter",
    .type = OBS_SOURCE_TYPE_FILTER,
    .output_flags = OBS_SOURCE_VIDEO,
    .get_name = light_fx_get_name,
    .create = light_fx_create,
    .destroy = light_fx_destroy,
    .update = light_fx_update,
    .get_defaults = light_fx_defaults,
    .get_properties = light_fx_properties,
    .video_render = light_fx_render,
};
