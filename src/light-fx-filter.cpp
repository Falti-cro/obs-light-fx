#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>

#include <cstring>

struct light_fx_filter {
    obs_source_t *context = nullptr;
    obs_source_t *depth_source = nullptr;
    gs_effect_t *effect = nullptr;
    gs_texrender_t *depth_texrender = nullptr;
    gs_eparam_t *light_pos_param = nullptr;
    gs_eparam_t *light_color_param = nullptr;
    gs_eparam_t *light_radius_param = nullptr;
    gs_eparam_t *light_softness_param = nullptr;
    gs_eparam_t *light_intensity_param = nullptr;
    gs_eparam_t *uv_size_param = nullptr;
    gs_eparam_t *depth_map_param = nullptr;
    gs_eparam_t *depth_enabled_param = nullptr;
    gs_eparam_t *depth_strength_param = nullptr;
    gs_eparam_t *depth_invert_param = nullptr;
    gs_eparam_t *depth_texel_size_param = nullptr;
    struct vec2 light_pos = {0.5f, 0.5f};
    struct vec4 light_color = {1.0f, 0.82f, 0.58f, 1.0f};
    float light_radius = 0.35f;
    float light_softness = 0.75f;
    float light_intensity = 0.65f;
    float depth_strength = 6.0f;
    bool light_enabled = true;
    bool depth_enabled = false;
    bool depth_invert = false;
};

const char *light_fx_get_name(void *)
{
    return obs_module_text("LightFX.Name");
}

static void light_fx_set_depth_source(light_fx_filter *filter, const char *name)
{
    obs_source_t *next = (name && name[0]) ? obs_get_source_by_name(name) : nullptr;
    if (next == filter->depth_source) {
        if (next)
            obs_source_release(next);
        return;
    }

    if (filter->depth_source)
        obs_source_release(filter->depth_source);
    filter->depth_source = next;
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

    filter->depth_enabled = obs_data_get_bool(settings, "depth_enabled");
    filter->depth_strength = (float)obs_data_get_double(settings, "depth_strength");
    filter->depth_invert = obs_data_get_bool(settings, "depth_invert");
    light_fx_set_depth_source(filter, obs_data_get_string(settings, "depth_source"));
}

void *light_fx_create(obs_data_t *settings, obs_source_t *source)
{
    auto *filter = new light_fx_filter;
    filter->context = source;

    obs_enter_graphics();
    filter->effect = gs_effect_create_from_file(
        obs_module_file("effects/light-fx.effect"), nullptr);
    filter->depth_texrender = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
    if (filter->effect) {
        filter->light_pos_param = gs_effect_get_param_by_name(filter->effect, "light_pos");
        filter->light_color_param = gs_effect_get_param_by_name(filter->effect, "light_color");
        filter->light_radius_param = gs_effect_get_param_by_name(filter->effect, "light_radius");
        filter->light_softness_param = gs_effect_get_param_by_name(filter->effect, "light_softness");
        filter->light_intensity_param = gs_effect_get_param_by_name(filter->effect, "light_intensity");
        filter->uv_size_param = gs_effect_get_param_by_name(filter->effect, "uv_size");
        filter->depth_map_param = gs_effect_get_param_by_name(filter->effect, "depth_map");
        filter->depth_enabled_param = gs_effect_get_param_by_name(filter->effect, "depth_enabled");
        filter->depth_strength_param = gs_effect_get_param_by_name(filter->effect, "depth_strength");
        filter->depth_invert_param = gs_effect_get_param_by_name(filter->effect, "depth_invert");
        filter->depth_texel_size_param = gs_effect_get_param_by_name(filter->effect, "depth_texel_size");
    }
    obs_leave_graphics();

    if (!filter->effect || !filter->depth_texrender) {
        blog(LOG_ERROR, "[Light FX] Failed to create rendering resources");
        obs_enter_graphics();
        if (filter->depth_texrender)
            gs_texrender_destroy(filter->depth_texrender);
        if (filter->effect)
            gs_effect_destroy(filter->effect);
        obs_leave_graphics();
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

    if (filter->depth_source)
        obs_source_release(filter->depth_source);

    obs_enter_graphics();
    gs_texrender_destroy(filter->depth_texrender);
    gs_effect_destroy(filter->effect);
    obs_leave_graphics();
    delete filter;
}

static bool light_fx_render_depth(light_fx_filter *filter, gs_texture_t **texture,
                                  uint32_t *width, uint32_t *height)
{
    *texture = nullptr;
    *width = 0;
    *height = 0;

    if (!filter->depth_enabled || !filter->depth_source)
        return false;

    // Avoid rendering the filtered source into itself.
    obs_source_t *target = obs_filter_get_target(filter->context);
    if (target && filter->depth_source == target)
        return false;

    *width = obs_source_get_width(filter->depth_source);
    *height = obs_source_get_height(filter->depth_source);
    if (*width == 0 || *height == 0)
        return false;

    if (!gs_texrender_begin(filter->depth_texrender, *width, *height))
        return false;

    struct vec4 clear_color;
    vec4_zero(&clear_color);
    gs_clear(GS_CLEAR_COLOR, &clear_color, 1.0f, 0);
    obs_source_video_render(filter->depth_source);
    gs_texrender_end(filter->depth_texrender);

    *texture = gs_texrender_get_texture(filter->depth_texrender);
    return *texture != nullptr;
}

void light_fx_render(void *data, gs_effect_t *)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter || !filter->effect)
        return;

    if (!obs_source_process_filter_begin(filter->context, GS_RGBA,
                                         OBS_ALLOW_DIRECT_RENDERING))
        return;

    gs_texture_t *depth_texture = nullptr;
    uint32_t depth_width = 0;
    uint32_t depth_height = 0;
    const bool has_depth = light_fx_render_depth(filter, &depth_texture,
                                                  &depth_width, &depth_height);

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
    if (filter->depth_map_param && depth_texture)
        gs_effect_set_texture(filter->depth_map_param, depth_texture);
    if (filter->depth_enabled_param)
        gs_effect_set_float(filter->depth_enabled_param, has_depth ? 1.0f : 0.0f);
    if (filter->depth_strength_param)
        gs_effect_set_float(filter->depth_strength_param, filter->depth_strength);
    if (filter->depth_invert_param)
        gs_effect_set_float(filter->depth_invert_param, filter->depth_invert ? 1.0f : 0.0f);
    if (filter->depth_texel_size_param) {
        struct vec2 texel_size = {
            depth_width ? 1.0f / (float)depth_width : 1.0f,
            depth_height ? 1.0f / (float)depth_height : 1.0f
        };
        gs_effect_set_vec2(filter->depth_texel_size_param, &texel_size);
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

    obs_properties_add_text(props, "depth_source",
        obs_module_text("LightFX.DepthSource"), OBS_TEXT_DEFAULT);
    obs_properties_add_bool(props, "depth_enabled",
        obs_module_text("LightFX.EnableDepth"));
    obs_properties_add_bool(props, "depth_invert",
        obs_module_text("LightFX.InvertDepth"));
    obs_properties_add_float_slider(props, "depth_strength",
        obs_module_text("LightFX.DepthStrength"), 0.0, 20.0, 0.1);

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

    obs_data_set_default_string(settings, "depth_source", "");
    obs_data_set_default_bool(settings, "depth_enabled", false);
    obs_data_set_default_bool(settings, "depth_invert", false);
    obs_data_set_default_double(settings, "depth_strength", 6.0);
}

struct obs_source_info light_fx_filter_info = {};
