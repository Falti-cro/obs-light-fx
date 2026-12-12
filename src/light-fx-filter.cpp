#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>

struct light_fx_filter {
    obs_source_t *context = nullptr;
    gs_effect_t *effect = nullptr;
    gs_eparam_t *light_pos_param = nullptr;
    gs_eparam_t *light_color_param = nullptr;
    gs_eparam_t *light_radius_param = nullptr;
    gs_eparam_t *light_softness_param = nullptr;
    gs_eparam_t *light_intensity_param = nullptr;
    gs_eparam_t *uv_size_param = nullptr;
    struct vec2 light_pos = {0.5f, 0.5f};
    struct vec4 light_color = {1.0f, 0.82f, 0.58f, 1.0f};
    float light_radius = 0.35f;
    float light_softness = 0.75f;
    float light_intensity = 0.65f;
    bool light_enabled = true;
};

const char *light_fx_get_name(void *)
{
    return obs_module_text("LightFX.Name");
}

void light_fx_update(void *data, obs_data_t *settings)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter || !settings)
        return;

    filter->light_enabled = obs_data_get_bool(settings, "light_enabled");
    filter->light_pos.x = (float)obs_data_get_double(settings, "light_x");
    filter->light_pos.y = (float)obs_data_get_double(settings, "light_y");
    filter->light_radius = (float)obs_data_get_double(settings, "light_radius");
    filter->light_softness = (float)obs_data_get_double(settings, "light_softness");
    filter->light_intensity = (float)obs_data_get_double(settings, "light_intensity");

    filter->light_color.x = (float)obs_data_get_double(settings, "light_red");
    filter->light_color.y = (float)obs_data_get_double(settings, "light_green");
    filter->light_color.z = (float)obs_data_get_double(settings, "light_blue");
    filter->light_color.w = 1.0f;
}

void *light_fx_create(obs_data_t *settings, obs_source_t *source)
{
    auto *filter = new light_fx_filter;
    filter->context = source;

    obs_enter_graphics();
    filter->effect = gs_effect_create_from_file(
        obs_module_file("effects/light-fx.effect"), nullptr);
    if (filter->effect) {
        filter->light_pos_param = gs_effect_get_param_by_name(filter->effect, "light_pos");
        filter->light_color_param = gs_effect_get_param_by_name(filter->effect, "light_color");
        filter->light_radius_param = gs_effect_get_param_by_name(filter->effect, "light_radius");
        filter->light_softness_param = gs_effect_get_param_by_name(filter->effect, "light_softness");
        filter->light_intensity_param = gs_effect_get_param_by_name(filter->effect, "light_intensity");
        filter->uv_size_param = gs_effect_get_param_by_name(filter->effect, "uv_size");
    }
    obs_leave_graphics();

    if (!filter->effect) {
        blog(LOG_ERROR, "[Light FX] Failed to load light-fx.effect");
        delete filter;
        return nullptr;
    }

    light_fx_update(filter, settings);
    return filter;
}

void light_fx_destroy(void *data)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter)
        return;

    obs_enter_graphics();
    gs_effect_destroy(filter->effect);
    obs_leave_graphics();
    delete filter;
}

void light_fx_render(void *data, gs_effect_t *)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter || !filter->effect)
        return;

    if (!obs_source_process_filter_begin(filter->context, GS_RGBA,
                                         OBS_ALLOW_DIRECT_RENDERING))
        return;

    const float intensity = filter->light_enabled ? filter->light_intensity : 0.0f;
    if (filter->light_pos_param)
        gs_effect_set_vec2(filter->light_pos_param, &filter->light_pos);
    if (filter->light_color_param)
        gs_effect_set_vec4(filter->light_color_param, &filter->light_color);
    if (filter->light_radius_param)
        gs_effect_set_float(filter->light_radius_param, filter->light_radius);
    if (filter->light_softness_param)
        gs_effect_set_float(filter->light_softness_param, filter->light_softness);
    if (filter->light_intensity_param)
        gs_effect_set_float(filter->light_intensity_param, intensity);
    if (filter->uv_size_param) {
        struct vec2 source_size;
        source_size.x = (float)obs_source_get_base_width(filter->context);
        source_size.y = (float)obs_source_get_base_height(filter->context);
        gs_effect_set_vec2(filter->uv_size_param, &source_size);
    }

    obs_source_process_filter_end(filter->context, filter->effect, 0, 0);
}

obs_properties_t *light_fx_properties(void *)
{
    obs_properties_t *props = obs_properties_create();

    obs_properties_add_bool(props, "light_enabled",
        obs_module_text("LightFX.EnableLight"));

    obs_properties_add_float_slider(props, "light_x",
        obs_module_text("LightFX.PositionX"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_y",
        obs_module_text("LightFX.PositionY"), 0.0, 1.0, 0.01);

    obs_properties_add_float_slider(props, "light_radius",
        obs_module_text("LightFX.Radius"), 0.02, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_softness",
        obs_module_text("LightFX.Softness"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_intensity",
        obs_module_text("LightFX.Intensity"), 0.0, 2.0, 0.01);

    obs_properties_add_float_slider(props, "light_red",
        obs_module_text("LightFX.Red"), 0.0, 2.0, 0.01);
    obs_properties_add_float_slider(props, "light_green",
        obs_module_text("LightFX.Green"), 0.0, 2.0, 0.01);
    obs_properties_add_float_slider(props, "light_blue",
        obs_module_text("LightFX.Blue"), 0.0, 2.0, 0.01);

    return props;
}

void light_fx_defaults(obs_data_t *settings)
{
    obs_data_set_default_bool(settings, "light_enabled", true);
    obs_data_set_default_double(settings, "light_x", 0.5);
    obs_data_set_default_double(settings, "light_y", 0.5);
    obs_data_set_default_double(settings, "light_radius", 0.35);
    obs_data_set_default_double(settings, "light_softness", 0.75);
    obs_data_set_default_double(settings, "light_intensity", 0.65);
    obs_data_set_default_double(settings, "light_red", 1.0);
    obs_data_set_default_double(settings, "light_green", 0.82);
    obs_data_set_default_double(settings, "light_blue", 0.58);
}

struct obs_source_info light_fx_filter_info = {};
