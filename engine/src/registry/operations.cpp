#include "registry/operations.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <random>
#include <thread>

#include "build_id.h"
#include "compile/layout_check.h"
#include "core/clock.h"
#include "core/hash.h"
#include "export/render_job.h"
#include "render/compare.h"

namespace ae {
namespace {

constexpr const char* kApiVersion = "1.0";

const char* access_name(Access access) {
    switch (access) {
        case Access::read: return "read";
        case Access::write_project: return "write_project";
        case Access::render: return "render";
    }
    return "";
}

Outcome& fail(Outcome& outcome, int exit_code, const std::string& code, const std::string& message) {
    outcome.exit_code = exit_code;
    outcome.diagnostics.add(code, message);
    return outcome;
}

int exit_code_for(const Diagnostics& diagnostics) {
    const auto all = [&](std::string_view code) {
        return std::all_of(diagnostics.errors().begin(), diagnostics.errors().end(), [&](const Diagnostic& d) { return d.code == code; });
    };
    return all("E_IO") ? Exit::file_error : all("E_PATH_FORBIDDEN") ? Exit::not_permitted : Exit::invalid;
}

// One graphics card for the whole program, open while anything uses it.
std::shared_ptr<GpuDevice> graphics(bool allow_software, std::string& why_not) {
    static std::mutex mutex;
    static std::weak_ptr<GpuDevice> current;
    const std::scoped_lock lock(mutex);
    auto device = current.lock();
    if (device && (allow_software || !device->software())) return device;
    device = GpuDevice::open(allow_software, why_not);
    current = device;
    return device;
}

Json describe(const GpuDevice& gpu) {
    return {{"backend", "gpu"}, {"device", gpu.name()}, {"interface", gpu.interface_name()}, {"driver_version", gpu.driver()}, {"software", gpu.software()}};
}

std::string blend2d_name() {
    BLRuntimeBuildInfo build{};
    BLRuntime::query_build_info(&build);
    return "Blend2D " + std::to_string(build.major_version) + "." + std::to_string(build.minor_version) + "." + std::to_string(build.patch_version);
}

struct CheckedProject {
    Library library;
    ValidProject valid;
};

struct OpenedProject {
    Library library;
    ValidProject valid;
    std::shared_ptr<const CompiledProject> compiled;
    std::shared_ptr<const Resources> resources;
};

// Loads and validates a project.
std::optional<CheckedProject> check(const Session& session, const std::string& folder_name, Outcome& outcome) {
    const fs::path folder = path_from_utf8(folder_name);
    std::error_code error;
    if (!fs::is_directory(folder, error)) {
        fail(outcome, Exit::not_found, "E_IO", "There is no folder called \"" + folder_name + "\".");
        return std::nullopt;
    }
    if (session.workspace && !is_inside(*session.workspace, folder)) {
        fail(outcome, Exit::not_permitted, "E_PATH_FORBIDDEN", "\"" + folder_name + "\" is outside the workspace.");
        return std::nullopt;
    }
    auto library = Library::load(session.home, session.assets, outcome.diagnostics);
    std::optional<ValidProject> valid;
    if (library) valid = validate_project(folder, *library, outcome.diagnostics);
    if (!valid) {
        outcome.exit_code = exit_code_for(outcome.diagnostics);
        return std::nullopt;
    }
    outcome.project_id = valid->files.project.value()["id"].get<std::string>();
    return CheckedProject{std::move(*library), std::move(*valid)};
}

// The same, then compiles the project and loads its fonts and images.
std::optional<OpenedProject> open(const Session& session, const std::string& folder_name, Outcome& outcome) {
    auto checked = check(session, folder_name, outcome);
    if (!checked) return std::nullopt;
    auto& [library, valid] = *checked;
    auto compiled = compile_project(valid, library);
    auto resources = Resources::load(*compiled, valid, outcome.diagnostics);
    if (!resources) {
        outcome.exit_code = exit_code_for(outcome.diagnostics);
        return std::nullopt;
    }
    check_picture(*compiled, valid, outcome.diagnostics);
    return OpenedProject{std::move(library), std::move(valid), std::move(compiled), std::move(resources)};
}

// The GPU or the CPU, as the session wants.
std::optional<Renderer> choose_renderer(const Session& session, const OpenedProject& opened, Outcome& outcome) {
    std::shared_ptr<GpuDevice> gpu;
    if (session.renderer != "cpu") {
        const bool must = session.renderer == "gpu";
        std::string why_not;
        gpu = graphics(must, why_not);
        if (!gpu && must) {
            fail(outcome, Exit::render_failed, "E_GPU", "No graphics card can be used: " + why_not);
            return std::nullopt;
        }
        if (!gpu) outcome.diagnostics.add("W_NO_GPU", "The CPU draws, because no graphics card can be used: " + why_not);
    }
    return Renderer(opened.compiled, opened.resources, std::move(gpu));
}

Outcome info(const Session& session, const Json&) {
    Outcome out;
    const auto library = Library::load(session.home, session.assets, out.diagnostics);
    if (!library) {
        out.exit_code = exit_code_for(out.diagnostics);
        return out;
    }
    std::string why_not;
    const auto gpu = graphics(false, why_not);
    out.data["engine"] = {{"version", AE_VERSION},
                          {"build_id", AE_BUILD_ID},
                          {"renderer", gpu ? describe(*gpu) : Json{{"backend", "cpu"}, {"library", blend2d_name()}, {"why_not_gpu", why_not}}},
                          {"api_version", kApiVersion}};
    out.data["home"] = path_to_utf8(library->home());
    out.data["assets_folder"] = path_to_utf8(library->assets_folder());
    out.data["environments"] = Json::array();
    for (const auto& [id, unused] : library->environments()) out.data["environments"].push_back(id);
    out.data["schemas"] = Json::array();
    for (const auto& [kind, unused] : library->schemas().all()) out.data["schemas"].push_back(kind);
    out.data["asset_count"] = library->assets().size();
    out.data["operations"] = Json::array();
    for (const Operation& operation : operations())
        out.data["operations"].push_back({{"name", operation.name}, {"cli", operation.cli}, {"access", access_name(operation.access)}, {"description", operation.description}});
    return out;
}

Outcome validate(const Session& session, const Json& params) {
    Outcome out;
    const auto opened = open(session, params["project"].get<std::string>(), out);
    if (!opened) return out;
    const Json& project = opened->valid.files.project.value();
    const Json& timeline = opened->valid.files.timeline.value();
    out.data = {{"valid", true},
                {"duration_ms", opened->compiled->duration_ms},
                {"frames", opened->compiled->frames},
                {"objects", project["objects"].size()},
                {"shots", timeline["shots"].size()},
                {"clips", timeline["clips"].size()},
                // Said openly, so nobody takes "valid" to cover more than it does.
                {"not_checked", Json::array()}};
    for (const std::string& id : opened->compiled->placeholders) out.data["not_checked"].push_back("\"" + id + "\", whose component this version of the engine only draws as a labelled box");
    return out;
}

// Every time in the timeline as plain milliseconds, with references followed and presets taken apart.
Outcome resolve(const Session& session, const Json& params) {
    Outcome out;
    const auto checked = check(session, params["project"].get<std::string>(), out);
    if (!checked) return out;
    const ValidProject& valid = checked->valid;
    const Json& project = valid.files.project.value();
    const Json& timeline = valid.files.timeline.value();
    const auto whole = [](const Json& number) { return static_cast<std::int64_t>(number.get<double>()); };
    const std::int64_t duration = whole(timeline["duration_ms"]);
    const FrameRate fps{whole(project["canvas"]["fps"]["num"]), whole(project["canvas"]["fps"]["den"])};
    const auto span = [&](const Json& item) {
        const auto id = item["id"].get<std::string>();
        const std::int64_t start = valid.start_ms.at(id);
        return Json{{"id", id}, {"start_ms", start}, {"end_ms", start + valid.length_ms.at(id)}};
    };

    out.data = {{"duration_ms", duration}, {"frames", frame_count(duration, fps)}, {"fps", project["canvas"]["fps"]}, {"chunks", timeline["chunks"]}};
    out.data["shots"] = Json::array();
    const Json& shots = timeline["shots"];
    for (std::size_t i = 0; i < shots.size(); ++i) {
        const std::int64_t end = i + 1 < shots.size() ? valid.start_ms.at(shots[i + 1]["id"].get<std::string>()) : duration;
        out.data["shots"].push_back({{"id", shots[i]["id"]}, {"stage", shots[i]["stage"]}, {"preset", shots[i]["preset"]},
                                     {"start_ms", valid.start_ms.at(shots[i]["id"].get<std::string>())}, {"end_ms", end}});
    }

    out.data["clips"] = Json::array();
    for (const Json& clip : timeline["clips"]) {
        Json item = span(clip);
        for (const char* field : {"type", "target", "property", "action", "preset", "effect"})
            if (clip.contains(field)) item[field] = clip[field];
        if (clip["type"] == "preset") {
            item["parts"] = Json::array();
            for (const PrimitiveClip& part : valid.clips)
                if (part.clip_id == item["id"].get_ref<const std::string&>()) item["parts"].push_back({{"id", part.id}, {"property", part.property}, {"start_ms", part.start_ms}, {"end_ms", part.end_ms}});
        }
        out.data["clips"].push_back(std::move(item));
    }
    const auto by_start = [](const Json& a, const Json& b) { return a["start_ms"].get<std::int64_t>() < b["start_ms"].get<std::int64_t>(); };
    std::stable_sort(out.data["clips"].begin(), out.data["clips"].end(), by_start);

    out.data["audio"] = Json::object();
    for (const char* kind : {"dialogue", "sfx", "music"}) {
        Json& list = out.data["audio"][kind] = Json::array();
        for (const Json& item : timeline["audio"][kind]) {
            list.push_back(span(item));
            if (!item.contains("duration_ms")) list.back().erase("end_ms");  // A sound effect lasts as long as its file.
        }
        std::stable_sort(list.begin(), list.end(), by_start);
    }

    const Json& sounds = project["audio_mix"]["event_sounds"];
    out.data["events"] = Json::array();
    for (const Event& event : valid.events) {
        Json item = {{"name", event.name}, {"time_ms", event.time_ms}, {"clip_id", event.clip_id}};
        if (sounds.contains(event.name)) item["sound"] = sounds[event.name];
        out.data["events"].push_back(std::move(item));
    }
    return out;
}

Outcome preview(const Session& session, const Json& params) {
    Outcome out;
    const auto profile_name = params["profile"].get<std::string>();
    const Profile* profile = find_profile(profile_name);
    if (!profile) return fail(out, Exit::bad_usage, "E_PARAMS", "The profile must be draft, preview or final.");

    const auto folder_name = params["project"].get<std::string>();
    const auto renderer = open_project(session, folder_name, out);
    if (!renderer) return out;
    const CompiledProject& project = renderer->project();
    const auto at = params["at_ms"].get<std::int64_t>();
    if (at < 0 || at >= project.duration_ms)
        return fail(out, Exit::bad_usage, "E_PARAMS", "The time must be from 0 to " + std::to_string(project.duration_ms - 1) + " ms.");
    const std::int64_t frame = frame_at(at, project.fps);

    std::string name = params.value("out", "");
    if (name.empty()) name = "previews/frame_" + std::to_string(at) + (profile_name == "final" ? "" : "_" + profile_name) + ".png";
    const fs::path folder = path_from_utf8(folder_name);
    const fs::path relative = path_from_utf8(name);
    const fs::path target = folder / relative;
    if (relative.has_root_path() || has_reserved_name(path_to_utf8(relative)) || !is_inside(folder, target) || relative.extension() != ".png")
        return fail(out, Exit::not_permitted, "E_PATH_FORBIDDEN", "The output must be a .png file inside the project folder.");

    const PictureFormat format = format_of(*profile, project.width, project.height, project.fps);
    const BLImage image = renderer->render(frame, format.width, format.height);
    const std::vector<std::byte> png = encode_png(image);
    if (!write_file_atomic(target, png)) return fail(out, Exit::file_error, "E_IO", "Cannot write \"" + name + "\".");

    const Shot& shot = project.shot_at(frame_time(frame, project.fps));
    out.data = {{"frame", frame},
                {"at_ms", at},
                {"width", format.width},
                {"height", format.height},
                {"shot", shot.id},
                {"stage", project.stages[shot.stage].id},
                {"frame_hash", frame_hash(image)},
                {"renderer", describe_renderer(*renderer)},
                {"placeholders", project.placeholders},
                {"clips_not_drawn", project.clips_not_drawn}};
    out.outputs.push_back({{"kind", "frame"}, {"path", path_to_utf8(relative)}, {"bytes", png.size()}, {"sha256", sha256_hex(png)}});
    return out;
}

// Draws the same frames with the GPU and with the CPU, and compares looks, repeatability and speed.
Outcome gpu_check(const Session& session, const Json& params) {
    constexpr std::int64_t kFrames = 60;
    Outcome out;
    Session choice = session;
    choice.renderer = "gpu";
    const auto gpu = open_project(choice, params["project"].get<std::string>(), out);
    if (!gpu) return out;
    choice.renderer = "cpu";
    const auto cpu = open_project(choice, params["project"].get<std::string>(), out);
    if (!cpu) return out;

    const int width = static_cast<int>(gpu->project().width);
    const int height = static_cast<int>(gpu->project().height);
    std::vector<std::int64_t> frames;
    const std::int64_t all = gpu->project().frames;
    for (std::int64_t i = 0; i < std::min(all, kFrames); ++i) frames.push_back(i * all / std::min(all, kFrames));
    const unsigned workers = std::max(1u, std::thread::hardware_concurrency() / 2);
    const auto draw_all = [&](const Renderer& renderer, unsigned threads, double& ms_per_frame) {
        std::vector<BLImage> images(frames.size());
        std::atomic<std::size_t> next = 0;
        std::mutex mutex;
        std::exception_ptr error;
        renderer.render(frames.front(), width, height);  // Loads artwork, which is not what is measured.
        const auto start = std::chrono::steady_clock::now();
        std::vector<std::thread> pool;
        for (unsigned i = 0; i < threads; ++i)
            pool.emplace_back([&] {
                try {
                    for (std::size_t turn; (turn = next++) < frames.size();) images[turn] = renderer.render(frames[turn], width, height);
                } catch (...) {
                    const std::scoped_lock lock(mutex);
                    error = std::current_exception();
                }
            });
        for (std::thread& thread : pool) thread.join();
        if (error) std::rethrow_exception(error);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / static_cast<double>(frames.size());
        ms_per_frame = std::round(ms * 100.0) / 100.0;
        return images;
    };
    double gpu_one = 0.0;
    double gpu_many = 0.0;
    double cpu_one = 0.0;
    double cpu_many = 0.0;
    const auto drawn = draw_all(*gpu, 1, gpu_one);
    const auto again = draw_all(*gpu, workers, gpu_many);
    const auto reference = draw_all(*cpu, 1, cpu_one);
    draw_all(*cpu, workers, cpu_many);

    bool repeatable = true;
    Difference worst{1000.0, 0, 0.0};
    for (std::size_t i = 0; i < frames.size(); ++i) {
        repeatable = repeatable && frame_hash(drawn[i]) == frame_hash(again[i]);
        const Difference difference = compare(drawn[i], reference[i]);
        worst.psnr = std::min(worst.psnr, difference.psnr);
        worst.largest = std::max(worst.largest, difference.largest);
    }
    out.data = {{"renderer", describe_renderer(*gpu)},
                {"frames", frames.size()},
                {"width", width},
                {"height", height},
                {"repeatable", repeatable},
                {"looks_the_same", worst.psnr >= 45.0},
                {"lowest_psnr_db", std::round(worst.psnr * 10.0) / 10.0},
                {"largest_difference", worst.largest},
                {"workers", workers},
                {"ms_per_frame", {{"gpu_one_worker", gpu_one}, {"gpu_all_workers", gpu_many}, {"cpu_one_worker", cpu_one}, {"cpu_all_workers", cpu_many}}}};
    if (!repeatable || worst.psnr < 45.0) fail(out, Exit::render_failed, "E_GPU", "This graphics card does not draw frames reliably. Use the CPU: --renderer cpu.");
    return out;
}

// Makes a video. `params` may name a profile, one chunk to show alone, or one to draw again.
Outcome render(const Session& session, const Json& params, const std::string& profile) {
    Outcome out;
    RenderRequest request;
    request.profile = profile;
    request.chunk = params.value("only_chunk", "");
    request.redo = params.value("redo_chunk", "");
    request.encoder = params.value("encoder", "auto");
    request.ffmpeg = params.value("ffmpeg", "");
    request.workers = params.value("workers", 0);
    request.log = session.log;
    if (!find_profile(profile)) return fail(out, Exit::bad_usage, "E_PARAMS", "The profile must be draft, preview or final.");
    const std::vector<std::string> encoders = {"auto", "h264_nvenc", "h264_amf", "h264_qsv", "libx264"};
    if (std::find(encoders.begin(), encoders.end(), request.encoder) == encoders.end()) return fail(out, Exit::bad_usage, "E_PARAMS", "The encoder must be auto, h264_nvenc, h264_amf, h264_qsv or libx264.");
    if (request.workers < 0 || request.workers > 64) return fail(out, Exit::bad_usage, "E_PARAMS", "The number of workers must be from 1 to 64, or 0 to let the engine choose.");

    auto opened = open(session, params["project"].get<std::string>(), out);
    if (!opened) return out;
    const auto renderer = choose_renderer(session, *opened, out);
    if (!renderer) return out;
    request.renderer = describe_renderer(*renderer);
    std::string why_not;
    // The card also matters when the CPU draws, because it may still encode.
    if (const auto card = renderer->gpu() ? nullptr : graphics(false, why_not); card || renderer->gpu()) {
        const GpuDevice& gpu = card ? *card : *renderer->gpu();
        request.graphics = gpu.name() + " " + gpu.driver();
    }
    try {
        RenderReport report = render_video(*renderer, opened->valid, opened->library, request, out.diagnostics);
        out.data = std::move(report.data);
        out.outputs = std::move(report.outputs);
        out.render_id = std::move(report.render_id);
    } catch (const ExportError& error) {
        static const std::map<std::string, int> codes = {{"E_FFMPEG", Exit::tool_failed}, {"E_IO", Exit::file_error}, {"E_CANCELLED", Exit::cancelled}, {"E_REF_UNKNOWN", Exit::not_found}, {"E_ASSET_FORMAT", Exit::invalid}, {"E_CHUNK_COVERAGE", Exit::invalid}};
        const auto code = codes.find(error.code);
        fail(out, code == codes.end() ? int{Exit::render_failed} : code->second, error.code, error.what());
    }
    return out;
}

Outcome render_preview(const Session& session, const Json& params) { return render(session, params, params.value("profile", "preview")); }
Outcome render_final(const Session& session, const Json& params) { return render(session, params, "final"); }
Outcome render_chunk(const Session& session, const Json& params) { return render(session, params, params.value("profile", "final")); }

// The folder of a project whose renders are asked about. The project itself need not be valid.
std::optional<fs::path> render_folder(const Session& session, const Json& params, Outcome& out) {
    const auto name = params["project"].get<std::string>();
    const fs::path folder = path_from_utf8(name);
    std::error_code error;
    if (!fs::is_directory(folder, error)) fail(out, Exit::not_found, "E_IO", "There is no folder called \"" + name + "\".");
    else if (session.workspace && !is_inside(*session.workspace, folder)) fail(out, Exit::not_permitted, "E_PATH_FORBIDDEN", "\"" + name + "\" is outside the workspace.");
    else return folder;
    return std::nullopt;
}

Outcome render_inspect(const Session& session, const Json& params) {
    Outcome out;
    const auto folder = render_folder(session, params, out);
    if (!folder) return out;
    auto state = inspect_render(*folder, params.value("render", ""));
    if (!state) return fail(out, Exit::not_found, "E_REF_UNKNOWN", "There is no such render in this project.");
    out.render_id = state->status.value("render_id", "");
    out.data = {{"running", state->running}, {"status", std::move(state->status)}};
    return out;
}

Outcome render_cancel(const Session& session, const Json& params) {
    Outcome out;
    const auto folder = render_folder(session, params, out);
    if (!folder) return out;
    if (!cancel_render(*folder, params.value("render", ""))) return fail(out, Exit::not_found, "E_REF_UNKNOWN", "There is no such render that still runs.");
    out.data = {{"cancelling", true}};
    return out;
}

Result wrap(const std::string& name, Outcome outcome, std::chrono::system_clock::time_point started_at, std::chrono::steady_clock::time_point started) {
    static constexpr char digits[] = "0123456789abcdef";
    std::random_device random;
    std::string request_id = "req_";
    for (int i = 0; i < 12; ++i) request_id += digits[random() % 16];

    Json envelope = {{"ok", outcome.diagnostics.ok()},
                     {"operation", name},
                     {"api_version", kApiVersion},
                     {"engine_version", AE_VERSION},
                     {"request_id", request_id},
                     {"outputs", std::move(outcome.outputs)},
                     {"warnings", Json::array()},
                     {"timing",
                      {{"started_at", utc_timestamp(started_at)},
                       {"duration_ms", std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count()}}}};
    if (!outcome.render_id.empty()) envelope["render_id"] = outcome.render_id;
    if (!outcome.project_id.empty()) envelope["project_id"] = outcome.project_id;
    for (const Diagnostic& warning : outcome.diagnostics.warnings()) envelope["warnings"].push_back(warning.to_json());
    if (outcome.diagnostics.ok()) {
        envelope["data"] = std::move(outcome.data);
    } else {
        envelope["errors"] = Json::array();
        for (const Diagnostic& error : outcome.diagnostics.errors()) envelope["errors"].push_back(error.to_json());
    }
    return {outcome.exit_code, std::move(envelope)};
}

}  // namespace

const std::vector<Operation>& operations() {
    static const std::vector<Operation> all = {
        {"engine.info", "animator info", Access::read, "Shows the engine's version, folders, environments and operations.", info},
        {"project.validate", "animator project validate <dir>", Access::read, "Checks a project and reports every problem found, with file, line and a suggestion.", validate},
        {"timeline.resolve", "animator timeline resolve <dir>", Access::read, "Lists the final time of every shot, clip, audio item and event in milliseconds.", resolve},
        {"scene.preview", "animator scene preview <dir> --at <ms>", Access::render, "Draws one moment of a project as a PNG.", preview},
        {"engine.gpu_check", "animator gpu-check <dir>", Access::render, "Draws up to 60 frames of a project with the GPU and the CPU, and compares looks, repeatability and speed.", gpu_check},
        {"render.preview", "animator render preview <dir> [--chunk <id>]", Access::render, "Makes a small video with sound, of the whole project or one chunk, in previews/.", render_preview},
        {"render.final", "animator render final <dir>", Access::render, "Makes the finished video with sound and subtitles in final/. Chunks that have not changed are not drawn again.", render_final},
        {"render.regenerate_chunk", "animator render chunk <dir> <chunk>", Access::render, "Draws one chunk again and puts the finished video together.", render_chunk},
        {"render.inspect", "animator render inspect <dir> [--render <id>]", Access::read, "Shows the state of the latest render or a named one.", render_inspect},
        {"render.cancel", "animator render cancel <dir> [--render <id>]", Access::render, "Stops a running render. Its finished chunks are kept.", render_cancel}};
    return all;
}

std::optional<Renderer> open_project(const Session& session, const std::string& folder, Outcome& outcome) {
    auto opened = open(session, folder, outcome);
    if (!opened) return std::nullopt;
    return choose_renderer(session, *opened, outcome);
}

Json describe_renderer(const Renderer& renderer) {
    return renderer.gpu() ? describe(*renderer.gpu()) : Json{{"backend", "cpu"}, {"library", blend2d_name()}};
}

Result run_operation(const Session& session, const std::string& name, const Json& params) {
    return run_custom(session, name, [&](Outcome& outcome) {
        for (const Operation& operation : operations())
            if (operation.name == name) outcome = operation.run(session, params);
    });
}

Result run_custom(const Session& session, const std::string& name, const std::function<void(Outcome&)>& body) {
    const auto started_at = std::chrono::system_clock::now();
    const auto started = std::chrono::steady_clock::now();
    const auto operation = std::find_if(operations().begin(), operations().end(), [&](const Operation& o) { return o.name == name; });
    Outcome outcome;
    if (operation == operations().end()) {
        fail(outcome, Exit::bad_usage, "E_PARAMS", "There is no operation called \"" + name + "\".");
    } else if (std::find(session.allowed.begin(), session.allowed.end(), operation->access) == session.allowed.end()) {
        fail(outcome, Exit::not_permitted, "E_NOT_PERMITTED", "\"" + name + "\" needs the access class \"" + access_name(operation->access) + "\", which --allow leaves out.");
    } else {
        try {
            body(outcome);
        } catch (const GpuError& error) {
            outcome = {};
            fail(outcome, Exit::render_failed, "E_GPU", error.what());
        } catch (const std::exception& error) {
            outcome = {};
            fail(outcome, Exit::internal_error, "E_INTERNAL", error.what());
        }
    }
    return wrap(name, std::move(outcome), started_at, started);
}

Result usage_error(const std::string& message) {
    Outcome outcome;
    fail(outcome, Exit::bad_usage, "E_PARAMS", message);
    return wrap("cli", std::move(outcome), std::chrono::system_clock::now(), std::chrono::steady_clock::now());
}

const char* engine_version() { return AE_VERSION; }

}  // namespace ae
