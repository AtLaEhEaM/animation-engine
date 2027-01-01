#include "registry/operations.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <random>
#include <thread>

#include "compile/layout_check.h"
#include "core/clock.h"
#include "core/hash.h"
#include "export/render_job.h"
#include "registry/common.h"
#include "render/compare.h"

namespace ae {
namespace {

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

struct OpenedProject {
    Library library;
    ValidProject valid;
    std::shared_ptr<const CompiledProject> compiled;
    std::shared_ptr<const Resources> resources;
};

// Loads and checks a project, compiles it and loads its fonts and images.
std::optional<OpenedProject> open(const Session& session, const std::string& folder_name, Outcome& outcome) {
    auto checked = check_project(session, folder_name, outcome);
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
    if (!gpu && !opened.compiled->filters.empty()) outcome.diagnostics.add("W_NO_FILTERS", "The picture has no filters, because only a graphics card can draw them.");
    return Renderer(opened.compiled, opened.resources, std::move(gpu));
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
    const auto checked = check_project(session, params["project"].get<std::string>(), out);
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
                {"clips_not_drawn", project.clips_not_drawn},
                {"objects", objects_on_picture(project, frame_time(frame, project.fps))}};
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
    if (!gpu->project().filters.empty()) {
        fail(out, Exit::invalid, "E_PARAMS", "This project has filters, which only the graphics card draws, so the two cannot be compared. Take \"filters\" out of a copy of it.");
        return out;
    }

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
                const GraphicsThread uses_graphics;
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

// Makes a video: of the whole project, of `only_chunk` alone, or drawing `redo_chunk` again.
Outcome render(const Session& session, const Json& params, const std::string& profile, const std::string& only_chunk, const std::string& redo_chunk) {
    Outcome out;
    RenderRequest request;
    request.profile = profile;
    request.chunk = only_chunk;
    request.redo = redo_chunk;
    request.encoder = params["encoder"].get<std::string>();
    request.ffmpeg = session.ffmpeg;
    request.workers = static_cast<int>(params["workers"].get<double>());
    request.log = session.log;

    auto opened = open(session, params["project"].get<std::string>(), out);
    if (!opened) return out;
    const auto renderer = choose_renderer(session, *opened, out);
    if (!renderer) return out;
    request.renderer = describe_renderer(*renderer);
    if (session.render_started) request.started = [&](const std::string& id) { session.render_started(id, out.project_id); };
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

Outcome render_preview(const Session& session, const Json& params) { return render(session, params, params["profile"].get<std::string>(), params.value("chunk", ""), ""); }
Outcome render_final(const Session& session, const Json& params) { return render(session, params, "final", "", ""); }
Outcome render_chunk(const Session& session, const Json& params) { return render(session, params, params["profile"].get<std::string>(), "", params["chunk"].get<std::string>()); }

// The sound alone, to check its levels before any picture is drawn.
Outcome mix_audio(const Session& session, const Json& params) {
    Outcome out;
    const auto checked = check_project(session, params["project"].get<std::string>(), out);
    if (!checked) return out;
    try {
        const std::string without = params.value("without", "");
        const std::string name = without.empty() ? "audio/mix.wav" : "audio/mix_without_" + without + ".wav";
        const MixedSound mixed = mix_project(checked->valid, checked->library, out.diagnostics, without != "sounds" && without != "sounds_and_music", without != "music" && without != "sounds_and_music");
        const auto wav = encode_wav(mixed.sound);
        if (!write_file_atomic(checked->valid.files.folder / name, wav)) return fail(out, Exit::file_error, "E_IO", "Cannot write \"" + name + "\".");
        out.data = {{"audio", describe_mix(mixed)}, {"duration_ms", static_cast<std::int64_t>(mixed.sound.frames()) * 1000 / kSampleRate}};
        out.outputs.push_back(output_of("audio", name, wav));
    } catch (const ExportError& error) {
        fail(out, Exit::invalid, error.code, error.what());
    }
    return out;
}

Outcome render_inspect(const Session& session, const Json& params) {
    Outcome out;
    const auto folder = existing_folder(session, params["project"].get<std::string>(), out);
    if (!folder) return out;
    auto state = inspect_render(*folder, params.value("render", ""));
    if (!state) return fail(out, Exit::not_found, "E_REF_UNKNOWN", "There is no such render in this project.");
    out.render_id = state->status.value("render_id", "");
    out.data = {{"running", state->running}, {"status", std::move(state->status)}};
    return out;
}

Outcome render_cancel(const Session& session, const Json& params) {
    Outcome out;
    const auto folder = existing_folder(session, params["project"].get<std::string>(), out);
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

namespace {

Json parsed(const char* text) { return Json::parse(text); }
Json text(const std::string& description) { return {{"type", "string"}, {"minLength", 1}, {"description", description}}; }
Json choice(const std::string& description, std::vector<std::string> values, const Json& fallback = nullptr) {
    Json out = {{"type", "string"}, {"enum", std::move(values)}, {"description", description}};
    if (!fallback.is_null()) out["default"] = fallback;
    return out;
}

Parameter project_folder() { return {"project", "dir", text("The project folder."), true}; }
Parameter object_id(const char* what) {
    return {"id", "--id", {{"type", "string"}, {"pattern", "^[a-z][a-z0-9_]{0,63}$"}, {"description", what}}};
}
Parameter profile(const char* fallback) { return {"profile", "--profile", choice("Size and quality: a third of the size, half, or full.", {"draft", "preview", "final"}, fallback)}; }
std::vector<Parameter> for_rendering(std::vector<Parameter> first) {
    first.push_back({"encoder", "--encoder", choice("Who encodes the final profile. auto takes the first that works on this computer, graphics card first.", {"auto", "h264_nvenc", "h264_amf", "h264_qsv", "libx264"}, "auto")});
    first.push_back({"workers", "--workers", {{"type", "integer"}, {"minimum", 0}, {"maximum", 64}, {"default", 0}, {"description", "Threads that prepare frames. 0 lets the engine choose."}}});
    return first;
}

// The data of every operation that makes a video.
const char* const kRendered = R"json({ "type": "object",
  "required": ["profile", "width", "height", "fps", "frames", "frames_reused", "video_encoder", "ffmpeg", "renderer", "workers", "streams", "seconds", "audio", "chunks"],
  "description": "Through the API, the first answer has only \"started\": true and the render_id. This follows in the notification render.finished.",
  "properties": {
    "profile": { "type": "string" }, "width": { "type": "integer" }, "height": { "type": "integer" }, "fps": { "type": "object" },
    "frames": { "type": "integer" }, "frames_reused": { "type": "integer", "description": "Frames of chunks that looked the same as in an earlier render." },
    "video_encoder": { "type": "string" }, "ffmpeg": { "type": "string" }, "renderer": { "type": "object" }, "workers": { "type": "integer" },
    "streams": { "type": "object", "description": "What FFprobe found in the finished file." }, "seconds": { "type": "object" },
    "audio": { "type": "object", "required": ["silent"], "properties": { "silent": { "type": "boolean" }, "loudness_lufs": { "type": "number" }, "true_peak_db": { "type": "number" }, "gain_db": { "type": "number" }, "limiter_db": { "type": "number" } } },
    "chunks": { "type": "array", "items": { "type": "object", "required": ["id", "state", "first_frame", "frame_count", "frames_hash"] } } } })json";

}  // namespace

const std::vector<Operation>& operations() {
    static const std::vector<Operation> all = {
        // ---- What there is ----
        {"engine.info", {"info"}, "get_engine_info", Access::read, "Shows the engine's version, workspace, environments, project templates and operations. A good first call.", {},
         parsed(R"json({ "type": "object", "required": ["engine", "home", "assets_folder", "allowed", "environments", "project_templates", "schemas", "asset_count", "capability_sections", "operations"],
           "properties": { "engine": { "type": "object", "required": ["version", "build_id", "renderer", "api_version"] }, "home": { "type": "string" }, "assets_folder": { "type": "string" },
             "workspace": { "type": "string", "description": "Projects must be inside. Missing if any folder may be used." }, "allowed": { "type": "array", "items": { "type": "string" }, "description": "Access classes." },
             "environments": { "type": "array", "items": { "type": "string" } }, "project_templates": { "type": "object", "description": "What each is for, by name." }, "schemas": { "type": "array", "items": { "type": "string" } },
             "asset_count": { "type": "integer" }, "capability_sections": { "type": "object", "description": "Sections of engine.capabilities, with how many items each has." }, "operations": { "type": "array", "items": { "type": "object" } } } })json"),
         Json::object(), run_info},
        {"engine.capabilities", {"capabilities"}, "get_capabilities", Access::read,
         "Describes everything a project can use, with JSON Schemas and examples that work: actions, components, effects, properties, easings, error codes and more. The whole manifest is long, so ask for a section, or for one item of it.",
         {{"section", "--section", text("Only this part, such as \"actions\", \"components\", \"effects\", \"object_types\", \"transitions\" or \"error_codes\". engine.info lists them.")}, {"id", "--id", text("Only this item of the section, such as \"code.window\" of \"components\".")}},
         parsed(R"json({ "type": "object", "description": "Matches capabilities.schema.json, or has only the section asked for." })json"), {{"section", "effects"}, {"id", "spotlight"}}, run_capabilities},
        {"schema.export", {"schema", "export"}, "get_schema", Access::read, "Gives the JSON Schema of a file format, such as project or timeline.", {{"kind", "kind", text("project, timeline, alignment, or another name from engine.info."), true}},
         parsed(R"json({ "type": "object", "required": ["kind", "schema"], "properties": { "kind": { "type": "string" }, "schema": { "type": "object" }, "common": { "type": "object", "description": "common.schema.json, if the schema refers to it." } } })json"), {{"kind", "timeline"}}, run_schema_export},
        {"scene.list", {"scene", "list"}, "list_scenes", Access::read, "Lists the environments with their marks, monitors, layers and camera presets, in coordinates, for wide and vertical videos.", {{"id", "--id", text("Only this environment.")}},
         parsed(R"json({ "type": "object", "required": ["environments"], "properties": { "environments": { "type": "array", "items": { "type": "object", "required": ["id", "title", "layers", "layouts"],
           "properties": { "layouts": { "type": "object", "description": "landscape and portrait. A box is [x, y, width, height]; content on a monitor has the slot as its parent and slot_size to fill." } } } } } })json"), {{"id", "concept_stage"}}, run_scene_list},
        {"character.actions", {"character", "actions"}, "get_character_actions", Access::read, "Lists what a character can do, with parameters, channels and examples, and its expressions, moods, places and wardrobe.", {{"character", "id", text("balthazar or octopus."), true}},
         parsed(R"json({ "type": "object", "required": ["id", "actions", "expressions", "moods", "anchors", "parts", "channels", "properties", "wardrobe"], "properties": { "wardrobe": { "type": "object", "description": "Clothes and accessories by slot, for \"look\" of the character's object." }, "actions": { "type": "array", "items": { "type": "object", "required": ["name", "params_schema", "description", "example"] } } } })json"),
         {{"character", "octopus"}}, run_character_actions},
        {"assets.list", {"assets", "list"}, "list_assets", Access::read, "Lists the pictures, sounds and music in the library, in their newest versions.", {{"type", "--type", choice("Only this type.", {"sprite", "sprite_sheet", "background", "audio_sfx", "audio_music"})}},
         parsed(R"json({ "type": "object", "required": ["assets"], "properties": { "assets": { "type": "array", "items": { "type": "object", "required": ["id", "version", "type", "status"] } } } })json"), {{"type", "audio_sfx"}}, run_assets_list},
        {"assets.inspect", {"assets", "inspect"}, "inspect_asset", Access::read, "Shows all versions of an asset, its file, and the line that pins it in a project.", {{"asset", "id", text("The asset's ID, such as \"sfx.pop\"."), true}},
         parsed(R"json({ "type": "object", "required": ["id", "pin", "file", "versions"], "properties": { "pin": { "type": "object", "description": "For \"assets\" in project.json." } } })json"), {{"asset", "sfx.pop"}}, run_assets_inspect},
        // ---- Projects ----
        {"project.create", {"project", "create"}, "create_project", Access::write_project, "Makes a new project folder from a template: a valid project.json and timeline to edit. It never replaces anything.",
         {{"project", "dir", text("The new folder."), true}, {"template", "--template", {{"type", "string"}, {"default", "lesson"}, {"description", "Where to start from. engine.info lists the templates."}}}, object_id("The project's ID. By default made from the folder's name."), {"title", "--title", text("The project's title.")}},
         parsed(R"json({ "type": "object", "required": ["project", "template", "duration_ms"], "properties": { "project": { "type": "string", "description": "The full path of the folder." }, "template": { "type": "string" }, "duration_ms": { "type": "integer" } } })json"),
         {{"project", "my_video"}, {"title", "What is a pointer?"}}, run_project_create},
        {"project.inspect", {"project", "inspect"}, "inspect_project", Access::read, "Sums up a project: objects, shots, chunks, spoken lines, files and renders. It also works while the project still has mistakes.", {project_folder()},
         parsed(R"json({ "type": "object", "required": ["title", "valid", "error_count", "canvas", "duration_ms", "stages", "assets", "objects", "chunks", "shots", "camera_clips", "dialogue", "sfx", "music", "files", "renders"],
           "properties": { "valid": { "type": "boolean" }, "error_count": { "type": "integer" }, "objects": { "type": "array", "items": { "type": "object", "required": ["id", "type", "clips"] } }, "renders": { "type": "array", "items": { "type": "object", "required": ["render_id", "profile", "state", "running"] } } } })json"),
         {{"project", "my_video"}}, run_project_inspect},
        {"project.validate", {"project", "validate"}, "validate_project", Access::read, "Checks a project and reports every problem found, with file, line and a suggestion. Warnings do not stop a render, but should be read.", {project_folder()},
         parsed(R"json({ "type": "object", "required": ["valid", "duration_ms", "frames", "objects", "shots", "clips", "not_checked"], "properties": { "valid": { "const": true }, "duration_ms": { "type": "integer" }, "frames": { "type": "integer" }, "objects": { "type": "integer" }, "shots": { "type": "integer" }, "clips": { "type": "integer" },
           "not_checked": { "type": "array", "items": { "type": "string" }, "description": "What this version of the engine accepts without knowing it." } } })json"),
         {{"project", "my_video"}}, validate},
        {"project.migrate", {"project", "migrate"}, "", Access::write_project, "Copies a project to a new folder in the newest file format. The original is not changed.", {project_folder(), {"new_project", "new_dir", text("The new folder."), true}},
         parsed(R"json({ "type": "object", "required": ["project", "from", "to", "steps", "left_out"], "properties": { "steps": { "type": "array", "description": "Changes that were needed. Empty if the format was already the newest." }, "left_out": { "type": "array", "description": "Links that lead out of the project." } } })json"),
         {{"project", "my_video"}, {"new_project", "my_video_new"}}, run_project_migrate},
        {"project.package", {"project", "package"}, "", Access::write_project, "Packs a valid project into final/<id>.zip with everything needed to draw it again: its files, the finished video, the assets and fonts it uses, and a list with hashes.", {project_folder()},
         parsed(R"json({ "type": "object", "required": ["files", "has_video", "left_out"], "properties": { "files": { "type": "integer" }, "has_video": { "type": "boolean" }, "left_out": { "type": "array" } } })json"), {{"project", "my_video"}}, run_project_package},
        {"timeline.validate", {"timeline", "validate"}, "", Access::read, "Checks a timeline file, for example a draft beside the real one. With a project, names, times and values are checked too.",
         {{"file", "file", text("The timeline file."), true}, {"project", "--project", text("The project folder it is meant for.")}},
         parsed(R"json({ "type": "object", "required": ["valid", "checked", "duration_ms", "shots", "clips"], "properties": { "valid": { "const": true }, "checked": { "type": "string" } } })json"),
         {{"file", "my_video/timeline/timeline.json"}, {"project", "my_video"}}, run_timeline_validate},
        {"timeline.resolve", {"timeline", "resolve"}, "resolve_timeline", Access::read, "Lists the final time of every shot, clip, audio item and event in milliseconds, with references followed.", {project_folder()},
         parsed(R"json({ "type": "object", "required": ["duration_ms", "frames", "fps", "chunks", "shots", "clips", "audio", "events"], "properties": { "clips": { "type": "array", "items": { "type": "object", "required": ["id", "start_ms", "end_ms", "type"] } }, "events": { "type": "array", "items": { "type": "object", "required": ["name", "time_ms", "clip_id"] } } } })json"),
         {{"project", "my_video"}}, resolve},
        // ---- Pictures and videos ----
        {"scene.preview", {"scene", "preview"}, "preview_frame", Access::render, "Draws one moment of a project as a PNG. Look at a few moments of every shot before rendering a video.",
         {project_folder(), {"at_ms", "--at", {{"type", "integer"}, {"default", 0}, {"description", "The time in milliseconds."}}}, profile("final"), {"out", "--out", text("A .png path inside the project folder. By default previews/frame_<ms>.png.")}},
         parsed(R"json({ "type": "object", "required": ["frame", "at_ms", "width", "height", "shot", "stage", "frame_hash", "renderer", "placeholders", "clips_not_drawn", "objects"], "properties": { "frame_hash": { "type": "string", "description": "Equal for equal pictures." },
           "placeholders": { "type": "array", "description": "Objects drawn as labelled boxes, because this version cannot draw them." }, "clips_not_drawn": { "type": "array" },
           "objects": { "type": "array", "description": "The visible objects from back to front, and the parts of components, with the box each takes up: [left, top, width, height] in pixels of the canvas, whatever the profile. Use it to line things up. Boxes of characters are rough.", "items": { "type": "object", "required": ["id", "box"], "properties": { "id": { "type": "string" }, "box": { "type": "array", "items": { "type": "integer" } }, "parts": { "type": "object" } } } } } })json"),
         {{"project", "my_video"}, {"at_ms", 1000}, {"profile", "preview"}}, preview},
        {"engine.gpu_check", {"gpu-check"}, "", Access::render, "Draws up to 60 frames of a project with the graphics card and the CPU, and compares looks, repeatability and speed.", {project_folder()},
         parsed(R"json({ "type": "object", "required": ["renderer", "frames", "width", "height", "repeatable", "looks_the_same", "lowest_psnr_db", "largest_difference", "workers", "ms_per_frame"], "properties": { "repeatable": { "type": "boolean" }, "looks_the_same": { "type": "boolean" } } })json"),
         {{"project", "my_video"}}, gpu_check},
        {"audio.mix", {"audio", "mix"}, "mix_audio", Access::render, "Mixes the sound of a project into audio/mix.wav and measures its loudness, without drawing anything. Rendering a video does this too. With \"without\", it writes audio/mix_without_<what>.wav instead.",
         {project_folder(), {"without", "--without", choice("What to leave out. Voices always stay.", {"sounds", "music", "sounds_and_music"})}},
         parsed(R"json({ "type": "object", "required": ["audio", "duration_ms"], "properties": { "duration_ms": { "type": "integer" }, "audio": { "type": "object", "required": ["silent"], "properties": { "silent": { "type": "boolean" }, "loudness_lufs": { "type": "number" }, "true_peak_db": { "type": "number" }, "gain_db": { "type": "number" }, "limiter_db": { "type": "number" } } } } })json"),
         {{"project", "my_video"}}, mix_audio},
        {"render.preview", {"render", "preview"}, "render_preview", Access::render, "Makes a small video with sound, of the whole project or one chunk, in previews/. Every preview gets a new number.", for_rendering({project_folder(), {"chunk", "--chunk", text("Only this chunk.")}, profile("preview")}),
         parsed(kRendered), {{"project", "my_video"}, {"profile", "draft"}}, render_preview, true},
        {"render.final", {"render", "final"}, "render_final", Access::render, "Makes the finished video with sound and subtitles in final/. Chunks that look the same as before are not drawn again, also after a render that was stopped.", for_rendering({project_folder()}),
         parsed(kRendered), {{"project", "my_video"}}, render_final, true},
        {"render.regenerate_chunk", {"render", "chunk"}, "regenerate_chunk", Access::render, "Draws one chunk again, even if nothing changed, and puts the finished video together.", for_rendering({project_folder(), {"chunk", "chunk", text("The chunk to draw again."), true}, profile("final")}),
         parsed(kRendered), {{"project", "my_video"}, {"chunk", "chunk_01"}}, render_chunk, true},
        {"render.inspect", {"render", "inspect"}, "inspect_render", Access::read, "Shows how far a render is, and its files or errors once it has ended.", {project_folder(), {"render", "--render", text("ID of the render. By default the latest one.")}},
         parsed(R"json({ "type": "object", "required": ["running", "status"], "properties": { "running": { "type": "boolean" }, "status": { "type": "object", "description": "Matches render_status.schema.json.", "required": ["render_id", "state", "frames_done", "frames_total"] } } })json"),
         {{"project", "my_video"}}, render_inspect},
        {"render.cancel", {"render", "cancel"}, "cancel_render", Access::render, "Stops a running render. Its finished chunks are kept, so the next render goes on from there.", {project_folder(), {"render", "--render", text("ID of the render. By default the latest one.")}},
         parsed(R"json({ "type": "object", "required": ["cancelling"], "properties": { "cancelling": { "const": true } } })json"), {{"project", "my_video"}}, render_cancel}};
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

const Operation* find_operation(const std::string& name) {
    const auto found = std::find_if(operations().begin(), operations().end(), [&](const Operation& each) { return each.name == name; });
    return found == operations().end() ? nullptr : &*found;
}

std::string Operation::cli() const {
    std::string out = "animator";
    for (const std::string& word : command) out += " " + word;
    for (const Parameter& each : params) {
        std::string part = each.cli;
        if (!part.starts_with("--")) part = "<" + part + ">";
        else part += " <" + (each.name.ends_with("_ms") ? std::string("ms") : each.schema["type"] == "string" ? each.name : std::string("number")) + ">";
        out += each.required ? " " + part : " [" + part + "]";
    }
    return out;
}

Json Operation::params_schema() const {
    Json out = {{"type", "object"}, {"additionalProperties", false}, {"properties", Json::object()}};
    for (const Parameter& each : params) {
        out["properties"][each.name] = each.schema;
        if (each.required) out["required"].push_back(each.name);
    }
    return out;
}

Result run_operation(const Session& session, const std::string& name, const Json& params) {
    return run_custom(session, name, [&](Outcome& outcome) {
        static const SchemaSet schemas = [] {
            std::map<std::string, Json> all;
            for (const Operation& operation : operations()) all.emplace(operation.name, operation.params_schema());
            return SchemaSet(std::move(all));
        }();
        Diagnostics problems;
        if (!schemas.validate(JsonDoc::from_value(params, ""), name, problems)) {
            outcome.exit_code = Exit::bad_usage;
            for (Diagnostic problem : problems.errors()) {
                problem.code = "E_PARAMS";
                if (problem.pointer && !problem.pointer->empty()) problem.message = "\"" + problem.pointer->substr(1) + "\": " + problem.message;
                outcome.diagnostics.add(std::move(problem));
            }
            return;
        }
        const Operation& operation = *find_operation(name);
        Json complete = params;
        for (const Parameter& each : operation.params)
            if (each.schema.contains("default") && !complete.contains(each.name)) complete[each.name] = each.schema["default"];
        outcome = operation.run(session, complete);
    });
}

Result run_custom(const Session& session, const std::string& name, const std::function<void(Outcome&)>& body) {
    const auto started_at = std::chrono::system_clock::now();
    const auto started = std::chrono::steady_clock::now();
    const Operation* operation = find_operation(name);
    Outcome outcome;
    if (!operation) {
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

Json describe_backend() {
    std::string why_not;
    const auto gpu = graphics(false, why_not);
    return gpu ? describe(*gpu) : Json{{"backend", "cpu"}, {"library", blend2d_name()}, {"why_not_gpu", why_not}};
}

std::shared_ptr<GpuDevice> keep_graphics_open(const Session& session) {
    std::string why_not;
    return session.renderer == "cpu" ? nullptr : graphics(session.renderer == "gpu", why_not);
}

const char* engine_version() { return AE_VERSION; }

}  // namespace ae
