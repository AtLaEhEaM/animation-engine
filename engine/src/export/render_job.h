// Makes a video file out of a project: frames, sound, segments, the finished file and its subtitles.
//
// Every chunk becomes a segment under .animator/cache/segments, named after everything that decides its pixels.
// A segment that is already there is not drawn again, so a render that was killed goes on where it stopped, and
// a change to one chunk costs only that chunk.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "audio/mix.h"
#include "export/ffmpeg.h"
#include "render/renderer.h"

namespace ae {

struct RenderRequest {
    std::string profile = "final";
    std::string chunk;            // Only this one, if named. Goes to previews/, never to final/.
    std::string redo;             // Draw this chunk again even if its segment exists.
    std::string encoder = "auto";
    std::string ffmpeg;           // Path of the program, or empty to look for it.
    int workers = 0;              // 0 chooses.
    std::string graphics;         // The graphics card and its driver, or empty.
    Json renderer;                // Who draws, for the cache key and the report.
    std::function<void(const Json&)> log;  // Called now and then with progress.
    std::function<void(const std::string& render_id)> started;  // Called once, when the render can be inspected and cancelled.
};

struct RenderReport {
    std::string render_id;
    Json data = Json::object();
    Json outputs = Json::array();
};

// Throws ExportError or GpuError. Warnings go to `diagnostics`.
RenderReport render_video(const Renderer& renderer, const ValidProject& valid, const Library& library, const RenderRequest& request, Diagnostics& diagnostics);

// The sound of a whole project, with warnings about its levels. Throws ExportError.
MixedSound mix_project(const ValidProject& valid, const Library& library, Diagnostics& diagnostics, bool sounds = true, bool music = true);
// Its levels, as the results of renders have them.
Json describe_mix(const MixedSound& mixed);

// The status file of a render, or of the latest one if `render_id` is empty, and whether its process still runs.
// Nothing if there is none.
struct RenderState {
    Json status;
    bool running = false;
};
std::optional<RenderState> inspect_render(const fs::path& project, const std::string& render_id);
// The IDs of all renders of a project, oldest first.
std::vector<std::string> list_renders(const fs::path& project);
// Asks a running render to stop. False if there is no such render or it has ended.
bool cancel_render(const fs::path& project, const std::string& render_id);

}  // namespace ae
