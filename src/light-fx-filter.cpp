#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/platform.h>
#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>

#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <stdexcept>
#include <thread>
#include <vector>
#include <windows.h>

namespace {
std::atomic<uint64_t> g_depth_instance_counter{0};
// DirectML session creation is serialized across filter instances to avoid
// concurrent initialization against the same DX12 adapter.
std::mutex g_dml_session_creation_mutex;

void ORT_API_CALL ort_log_to_obs(void *, OrtLoggingLevel severity, const char *category,
                                 const char *logid, const char *code_location, const char *message)
{
    if (severity < ORT_LOGGING_LEVEL_WARNING) return;
    blog(LOG_WARNING, "[Light FX][ORT][%s] %s | %s | %s",
         category ? category : "unknown",
         logid ? logid : "no-logid",
         code_location ? code_location : "no-location",
         message ? message : "");
}
constexpr uint32_t DEPTH_WIDTH = 256;
constexpr uint32_t DEPTH_HEIGHT = 256;
constexpr size_t PIXEL_COUNT = size_t(DEPTH_WIDTH) * DEPTH_HEIGHT;

std::wstring utf8_to_wide(const char *text)
{
    if (!text || !*text) return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (count <= 0) return {};
    std::wstring result(size_t(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, result.data(), count);
    if (!result.empty() && result.back() == L'\0') result.pop_back();
    return result;
}

class DepthEstimator {
public:
    explicit DepthEstimator(std::string path) : model_path_(std::move(path)), instance_id_(++g_depth_instance_counter) { worker_ = std::thread([this] { run(); }); }
    ~DepthEstimator()
    {
        {
            std::lock_guard<std::mutex> lock(input_mutex_);
            stopping_ = true;
        }
        input_cv_.notify_one();
        if (worker_.joinable()) worker_.join();
    }

    void submit(const uint8_t *pixels, size_t bytes)
    {
        if (!pixels || bytes != PIXEL_COUNT * 4) return;
        {
            std::lock_guard<std::mutex> lock(input_mutex_);
            input_.assign(pixels, pixels + bytes);
            input_pending_ = true;
        }
        input_cv_.notify_one();
    }

    bool take_depth(std::vector<uint8_t> &out)
    {
        std::lock_guard<std::mutex> lock(output_mutex_);
        if (!output_ready_) return false;
        out.swap(output_);
        output_ready_ = false;
        return true;
    }

private:
    void run()
    {
        const char *stage = "startup";
        try {
            const auto *api = OrtGetApiBase();
            blog(LOG_INFO, "[Light FX][Depth][Instance %llu] Initializing MiDaS; ONNX Runtime %s; model=%s; input=%ux%u; DML adapter=0",
                 static_cast<unsigned long long>(instance_id_), api ? api->GetVersionString() : "unknown", model_path_.c_str(), DEPTH_WIDTH, DEPTH_HEIGHT);
            WIN32_FILE_ATTRIBUTE_DATA model_info{};
            const std::wstring initial_model_path = utf8_to_wide(model_path_.c_str());
            if (GetFileAttributesExW(initial_model_path.c_str(), GetFileExInfoStandard, &model_info)) {
                ULARGE_INTEGER model_size{};
                model_size.LowPart = model_info.nFileSizeLow;
                model_size.HighPart = model_info.nFileSizeHigh;
                blog(LOG_INFO, "[Light FX][Depth] Model file size: %.2f MiB", double(model_size.QuadPart) / (1024.0 * 1024.0));
            } else {
                blog(LOG_ERROR, "[Light FX][Depth] Cannot stat model file; Win32 error=%lu", GetLastError());
            }
            stage = "ONNX Runtime environment";
            // Temporary diagnostic verbosity: expose the exact ONNX Runtime/DirectML graph initialization failure.
            Ort::Env env(ORT_LOGGING_LEVEL_VERBOSE, "LightFXDepth", ort_log_to_obs, nullptr);
            Ort::SessionOptions options;
            options.SetLogSeverityLevel(0);
            options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_DISABLE_ALL);
            options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
            options.SetIntraOpNumThreads(1);
            // DirectML requires sequential execution and disabled memory-pattern
            // allocation. Without this, session creation can fail and silently
            // force the CPU fallback on otherwise supported GPUs.
            options.DisableMemPattern();

            bool use_dml = false;
            stage = "DirectML provider registration";
            blog(LOG_INFO, "[Light FX][Depth] Registering DirectML execution provider (adapter index 0)");
            OrtStatus *status = OrtSessionOptionsAppendExecutionProvider_DML(options, 0);
            if (!status) {
                use_dml = true;
                blog(LOG_INFO, "[Light FX][Depth] DirectML provider registration succeeded");
            } else {
                blog(LOG_ERROR, "[Light FX][Depth] DirectML provider registration failed: %s",
                     Ort::GetApi().GetErrorMessage(status));
                Ort::GetApi().ReleaseStatus(status);
                blog(LOG_WARNING, "[Light FX][Depth] Continuing with CPU inference");
            }

            stage = "model path validation";
            const std::wstring model_path = utf8_to_wide(model_path_.c_str());
            if (model_path.empty()) throw std::runtime_error("Invalid MiDaS model path");

            std::unique_ptr<Ort::Session> session;
            try {
                stage = use_dml ? "DirectML model/session initialization" : "CPU model/session initialization";
                blog(LOG_INFO, "[Light FX][Depth] Creating %s session; graph optimization=DISABLED; execution=SEQUENTIAL; memory pattern=disabled",
                     use_dml ? "DirectML" : "CPU");
                if (use_dml) {
                    blog(LOG_INFO, "[Light FX][Depth][Instance %llu] Waiting for DirectML session-creation lock",
                         static_cast<unsigned long long>(instance_id_));
                    std::lock_guard<std::mutex> dml_lock(g_dml_session_creation_mutex);
                    blog(LOG_INFO, "[Light FX][Depth][Instance %llu] Acquired DirectML session-creation lock",
                         static_cast<unsigned long long>(instance_id_));
                    session = std::make_unique<Ort::Session>(env, model_path.c_str(), options);
                } else {
                    session = std::make_unique<Ort::Session>(env, model_path.c_str(), options);
                }
                blog(LOG_INFO, "[Light FX][Depth] %s session created successfully", use_dml ? "DirectML" : "CPU");
            } catch (const Ort::Exception &e) {
                if (!use_dml) throw;
                blog(LOG_ERROR, "[Light FX][Depth][Instance %llu] DirectML session creation failed: %s", static_cast<unsigned long long>(instance_id_), e.what());
                blog(LOG_WARNING, "[Light FX][Depth] Retrying model initialization with CPU provider");
                Ort::SessionOptions cpu;
                cpu.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
                cpu.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
                cpu.SetIntraOpNumThreads(2);
                stage = "CPU fallback model/session initialization";
                session = std::make_unique<Ort::Session>(env, model_path.c_str(), cpu);
                use_dml = false;
                blog(LOG_INFO, "[Light FX][Depth] CPU fallback session created successfully");
            }

            stage = "model input/output inspection";
            Ort::AllocatorWithDefaultOptions allocator;
            auto input_name = session->GetInputNameAllocated(0, allocator);
            auto output_name = session->GetOutputNameAllocated(0, allocator);
            const char *input_names[] = {input_name.get()};
            const char *output_names[] = {output_name.get()};
            // Keep the owning TypeInfo objects alive explicitly while reading tensor metadata.
            const Ort::TypeInfo input_type_info = session->GetInputTypeInfo(0);
            const Ort::TypeInfo output_type_info = session->GetOutputTypeInfo(0);
            const Ort::ConstTensorTypeAndShapeInfo input_info = input_type_info.GetTensorTypeAndShapeInfo();
            const Ort::ConstTensorTypeAndShapeInfo output_info = output_type_info.GetTensorTypeAndShapeInfo();
            const auto input_dims = input_info.GetShape();
            const auto output_dims = output_info.GetShape();
            blog(LOG_INFO, "[Light FX][Depth] Model IO: input='%s' type=%d; output='%s' type=%d",
                 input_name.get(), int(input_info.GetElementType()), output_name.get(), int(output_info.GetElementType()));
            for (size_t i = 0; i < input_dims.size(); ++i)
                blog(LOG_INFO, "[Light FX][Depth] Input dimension[%zu]=%lld", i, static_cast<long long>(input_dims[i]));
            for (size_t i = 0; i < output_dims.size(); ++i)
                blog(LOG_INFO, "[Light FX][Depth] Output dimension[%zu]=%lld", i, static_cast<long long>(output_dims[i]));
            const std::array<int64_t, 4> shape = {1, 3, int64_t(DEPTH_HEIGHT), int64_t(DEPTH_WIDTH)};
            std::vector<float> tensor(PIXEL_COUNT * 3);
            std::vector<float> previous(PIXEL_COUNT, 0.0f);
            const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            stage = "depth inference loop";
            blog(LOG_INFO, "[Light FX][Depth] MiDaS Small ready; provider=%s; input tensor=[1,3,%u,%u]",
                 use_dml ? "DirectML" : "CPU", DEPTH_HEIGHT, DEPTH_WIDTH);
            uint64_t inference_count = 0;
            auto last_stats = std::chrono::steady_clock::now();

            for (;;) {
                std::vector<uint8_t> frame;
                {
                    std::unique_lock<std::mutex> lock(input_mutex_);
                    input_cv_.wait(lock, [this] { return stopping_ || input_pending_; });
                    if (stopping_) break;
                    frame.swap(input_);
                    input_pending_ = false;
                }

                for (size_t i = 0; i < PIXEL_COUNT; ++i) {
                    const float r = frame[i * 4 + 2] / 255.0f;
                    const float g = frame[i * 4 + 1] / 255.0f;
                    const float b = frame[i * 4 + 0] / 255.0f;
                    tensor[i] = (r - 0.485f) / 0.229f;
                    tensor[PIXEL_COUNT + i] = (g - 0.456f) / 0.224f;
                    tensor[PIXEL_COUNT * 2 + i] = (b - 0.406f) / 0.225f;
                }

                auto input_tensor = Ort::Value::CreateTensor<float>(
                    memory, tensor.data(), tensor.size(), shape.data(), shape.size());
                const auto inference_start = std::chrono::steady_clock::now();
                auto results = session->Run(Ort::RunOptions{nullptr}, input_names,
                                            &input_tensor, 1, output_names, 1);
                const auto inference_end = std::chrono::steady_clock::now();
                const double inference_ms = std::chrono::duration<double, std::milli>(inference_end - inference_start).count();
                ++inference_count;
                if (inference_count == 1 || inference_count % 100 == 0) {
                    const double elapsed_ms = std::chrono::duration<double, std::milli>(inference_end - last_stats).count();
                    blog(LOG_INFO, "[Light FX][Depth] Inference stats: count=%llu; last=%.1f ms; avg-window=%.1f ms; provider=%s",
                         static_cast<unsigned long long>(inference_count), inference_ms,
                         elapsed_ms / double(inference_count == 1 ? 1 : 100), use_dml ? "DirectML" : "CPU");
                    last_stats = inference_end;
                }
                const float *prediction = results.front().GetTensorData<float>();
                const size_t count = results.front().GetTensorTypeAndShapeInfo().GetElementCount();
                if (!prediction || count < PIXEL_COUNT) continue;

                float min_value = prediction[0], max_value = prediction[0];
                for (size_t i = 1; i < PIXEL_COUNT; ++i) {
                    min_value = std::min(min_value, prediction[i]);
                    max_value = std::max(max_value, prediction[i]);
                }
                const float range = std::max(max_value - min_value, 1.0e-6f);
                std::vector<uint8_t> depth(PIXEL_COUNT * 4);
                for (size_t i = 0; i < PIXEL_COUNT; ++i) {
                    float value = std::clamp((prediction[i] - min_value) / range, 0.0f, 1.0f);
                    value = previous[i] * 0.62f + value * 0.38f;
                    previous[i] = value;
                    const uint8_t v = uint8_t(value * 255.0f);
                    depth[i * 4 + 0] = v;
                    depth[i * 4 + 1] = v;
                    depth[i * 4 + 2] = v;
                    depth[i * 4 + 3] = 255;
                }
                {
                    std::lock_guard<std::mutex> lock(output_mutex_);
                    output_.swap(depth);
                    output_ready_ = true;
                }
            }
        } catch (const Ort::Exception &e) {
            blog(LOG_ERROR, "[Light FX][Depth] ONNX Runtime failure during '%s': %s", stage, e.what());
        } catch (const std::exception &e) {
            blog(LOG_ERROR, "[Light FX][Depth] Failure during '%s': %s", stage, e.what());
        } catch (...) {
            blog(LOG_ERROR, "[Light FX][Depth] Unknown failure during '%s'", stage);
        }
    }

    std::string model_path_;
    const uint64_t instance_id_;
    std::thread worker_;
    std::mutex input_mutex_;
    std::condition_variable input_cv_;
    std::vector<uint8_t> input_;
    bool input_pending_ = false;
    bool stopping_ = false;
    std::mutex output_mutex_;
    std::vector<uint8_t> output_;
    bool output_ready_ = false;
};

struct light_fx_filter {
    obs_source_t *context = nullptr;
    gs_effect_t *effect = nullptr;
    gs_texrender_t *capture_texrender = nullptr;
    gs_stagesurf_t *capture_stagesurf = nullptr;
    gs_texture_t *depth_texture = nullptr;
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
    float depth_update_fps = 5.0f;
    bool light_enabled = true;
    bool depth_enabled = true;
    bool has_depth = false;
    std::chrono::steady_clock::time_point last_capture{};
    std::unique_ptr<DepthEstimator> estimator;
    std::vector<uint8_t> pending_depth;
};

static bool capture_camera_frame(light_fx_filter *filter)
{
    obs_source_t *target = obs_filter_get_target(filter->context);
    if (!target) return false;
    const uint32_t source_width = obs_source_get_base_width(target);
    const uint32_t source_height = obs_source_get_base_height(target);
    if (!source_width || !source_height) return false;

    if (!gs_texrender_begin(filter->capture_texrender, DEPTH_WIDTH, DEPTH_HEIGHT))
        return false;
    struct vec4 clear = {0.0f, 0.0f, 0.0f, 1.0f};
    gs_clear(GS_CLEAR_COLOR, &clear, 1.0f, 0);
    gs_ortho(0.0f, float(DEPTH_WIDTH), 0.0f, float(DEPTH_HEIGHT), -100.0f, 100.0f);
    gs_matrix_push();
    gs_matrix_scale3f(float(DEPTH_WIDTH) / float(source_width),
                      float(DEPTH_HEIGHT) / float(source_height), 1.0f);
    obs_source_t *parent = obs_filter_get_parent(filter->context);
    const uint32_t parent_flags = parent ? obs_source_get_output_flags(parent) : 0;
    const bool custom_draw = (parent_flags & OBS_SOURCE_CUSTOM_DRAW) != 0;
    const bool async_video = (parent_flags & OBS_SOURCE_ASYNC) != 0;
    if (target == parent && !custom_draw && !async_video)
        obs_source_default_render(target);
    else
        obs_source_video_render(target);
    gs_matrix_pop();
    gs_texrender_end(filter->capture_texrender);

    gs_texture_t *texture = gs_texrender_get_texture(filter->capture_texrender);
    if (!texture) return false;
    gs_stage_texture(filter->capture_stagesurf, texture);
    gs_flush();

    uint8_t *mapped = nullptr;
    uint32_t linesize = 0;
    if (!gs_stagesurface_map(filter->capture_stagesurf, &mapped, &linesize))
        return false;

    std::vector<uint8_t> bgra(PIXEL_COUNT * 4);
    for (uint32_t y = 0; y < DEPTH_HEIGHT; ++y)
        memcpy(bgra.data() + size_t(y) * DEPTH_WIDTH * 4,
               mapped + size_t(y) * linesize, DEPTH_WIDTH * 4);
    gs_stagesurface_unmap(filter->capture_stagesurf);
    filter->estimator->submit(bgra.data(), bgra.size());
    return true;
}
} // namespace

const char *light_fx_get_name(void *)
{
    return obs_module_text("LightFX.Name");
}

void light_fx_update(void *data, obs_data_t *settings)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter || !settings) return;
    filter->light_enabled = obs_data_get_bool(settings, "light_enabled");
    filter->light_pos.x = float(obs_data_get_double(settings, "light_x"));
    filter->light_pos.y = float(obs_data_get_double(settings, "light_y"));
    filter->light_radius = float(obs_data_get_double(settings, "light_radius"));
    filter->light_softness = float(obs_data_get_double(settings, "light_softness"));
    filter->light_intensity = float(obs_data_get_double(settings, "light_intensity"));
    filter->light_color.x = float(obs_data_get_double(settings, "light_red"));
    filter->light_color.y = float(obs_data_get_double(settings, "light_green"));
    filter->light_color.z = float(obs_data_get_double(settings, "light_blue"));
    filter->light_color.w = 1.0f;
    filter->depth_enabled = obs_data_get_bool(settings, "depth_enabled");
    filter->depth_strength = float(obs_data_get_double(settings, "depth_strength"));
    filter->depth_update_fps = float(obs_data_get_double(settings, "depth_update_fps"));
}

void *light_fx_create(obs_data_t *settings, obs_source_t *source)
{
    auto *filter = new light_fx_filter;
    filter->context = source;

    char *effect_path = obs_module_file("effects/light-fx.effect");
    obs_enter_graphics();
    filter->effect = gs_effect_create_from_file(effect_path, nullptr);
    filter->capture_texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
    filter->capture_stagesurf = gs_stagesurface_create(DEPTH_WIDTH, DEPTH_HEIGHT, GS_BGRA);
    filter->depth_texture = gs_texture_create(DEPTH_WIDTH, DEPTH_HEIGHT, GS_RGBA, 1, nullptr, GS_DYNAMIC);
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
    if (effect_path) bfree(effect_path);

    if (!filter->effect || !filter->capture_texrender || !filter->capture_stagesurf ||
        !filter->depth_texture) {
        blog(LOG_ERROR, "[Light FX] Failed to create rendering resources");
        obs_enter_graphics();
        if (filter->depth_texture) gs_texture_destroy(filter->depth_texture);
        if (filter->capture_stagesurf) gs_stagesurface_destroy(filter->capture_stagesurf);
        if (filter->capture_texrender) gs_texrender_destroy(filter->capture_texrender);
        if (filter->effect) gs_effect_destroy(filter->effect);
        obs_leave_graphics();
        delete filter;
        return nullptr;
    }

    char *model_path = obs_module_file("models/model-small.onnx");
    if (model_path) {
        filter->estimator = std::make_unique<DepthEstimator>(model_path);
        bfree(model_path);
    }
    if (!filter->estimator) {
        blog(LOG_ERROR, "[Light FX] Could not locate MiDaS Small model");
        obs_enter_graphics();
        gs_texture_destroy(filter->depth_texture);
        gs_stagesurface_destroy(filter->capture_stagesurf);
        gs_texrender_destroy(filter->capture_texrender);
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
    if (!filter) return;
    filter->estimator.reset();
    obs_enter_graphics();
    gs_texture_destroy(filter->depth_texture);
    gs_stagesurface_destroy(filter->capture_stagesurf);
    gs_texrender_destroy(filter->capture_texrender);
    gs_effect_destroy(filter->effect);
    obs_leave_graphics();
    delete filter;
}

void light_fx_render(void *data, gs_effect_t *)
{
    auto *filter = static_cast<light_fx_filter *>(data);
    if (!filter || !filter->effect) return;

    if (filter->depth_enabled && filter->estimator) {
        const auto now = std::chrono::steady_clock::now();
        const auto interval = std::chrono::milliseconds(
            int(1000.0f / std::clamp(filter->depth_update_fps, 1.0f, 15.0f)));
        if (filter->last_capture.time_since_epoch().count() == 0 || now - filter->last_capture >= interval) {
            capture_camera_frame(filter);
            filter->last_capture = now;
        }
        if (filter->estimator->take_depth(filter->pending_depth) &&
            filter->pending_depth.size() == PIXEL_COUNT * 4) {
            gs_texture_set_image(filter->depth_texture, filter->pending_depth.data(),
                                 DEPTH_WIDTH * 4, false);
            filter->has_depth = true;
        }
    }

    if (!obs_source_process_filter_begin(filter->context, GS_RGBA,
                                         OBS_ALLOW_DIRECT_RENDERING))
        return;

    const float intensity = filter->light_enabled ? filter->light_intensity : 0.0f;
    if (filter->light_pos_param) gs_effect_set_vec2(filter->light_pos_param, &filter->light_pos);
    if (filter->light_color_param) gs_effect_set_vec4(filter->light_color_param, &filter->light_color);
    if (filter->light_radius_param) gs_effect_set_float(filter->light_radius_param, filter->light_radius);
    if (filter->light_softness_param) gs_effect_set_float(filter->light_softness_param, filter->light_softness);
    if (filter->light_intensity_param) gs_effect_set_float(filter->light_intensity_param, intensity);
    if (filter->uv_size_param) {
        struct vec2 size = {float(obs_source_get_base_width(filter->context)),
                            float(obs_source_get_base_height(filter->context))};
        gs_effect_set_vec2(filter->uv_size_param, &size);
    }
    if (filter->depth_map_param) gs_effect_set_texture(filter->depth_map_param, filter->depth_texture);
    if (filter->depth_enabled_param)
        gs_effect_set_float(filter->depth_enabled_param,
                            filter->depth_enabled && filter->has_depth ? 1.0f : 0.0f);
    if (filter->depth_strength_param) gs_effect_set_float(filter->depth_strength_param, filter->depth_strength);
    if (filter->depth_invert_param) gs_effect_set_float(filter->depth_invert_param, 0.0f);
    if (filter->depth_texel_size_param) {
        struct vec2 texel = {1.0f / float(DEPTH_WIDTH), 1.0f / float(DEPTH_HEIGHT)};
        gs_effect_set_vec2(filter->depth_texel_size_param, &texel);
    }
    obs_source_process_filter_end(filter->context, filter->effect, 0, 0);
}

obs_properties_t *light_fx_properties(void *)
{
    obs_properties_t *props = obs_properties_create();
    obs_properties_add_bool(props, "light_enabled", obs_module_text("LightFX.EnableLight"));
    obs_properties_add_float_slider(props, "light_x", obs_module_text("LightFX.PositionX"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_y", obs_module_text("LightFX.PositionY"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_radius", obs_module_text("LightFX.Radius"), 0.02, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_softness", obs_module_text("LightFX.Softness"), 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(props, "light_intensity", obs_module_text("LightFX.Intensity"), 0.0, 2.0, 0.01);
    obs_properties_add_float_slider(props, "light_red", obs_module_text("LightFX.Red"), 0.0, 2.0, 0.01);
    obs_properties_add_float_slider(props, "light_green", obs_module_text("LightFX.Green"), 0.0, 2.0, 0.01);
    obs_properties_add_float_slider(props, "light_blue", obs_module_text("LightFX.Blue"), 0.0, 2.0, 0.01);
    obs_properties_add_bool(props, "depth_enabled", obs_module_text("LightFX.EnableDepth"));
    obs_properties_add_float_slider(props, "depth_strength", obs_module_text("LightFX.DepthStrength"), 0.0, 20.0, 0.1);
    obs_properties_add_float_slider(props, "depth_update_fps", obs_module_text("LightFX.DepthFPS"), 1.0, 15.0, 1.0);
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
    obs_data_set_default_bool(settings, "depth_enabled", true);
    obs_data_set_default_double(settings, "depth_strength", 6.0);
    obs_data_set_default_double(settings, "depth_update_fps", 5.0);
}

struct obs_source_info light_fx_filter_info = {};
