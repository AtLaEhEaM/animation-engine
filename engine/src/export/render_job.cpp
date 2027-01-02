#include "export/render_job.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <thread>

#include "core/clock.h"
#include "core/hash.h"
#include "export/subtitles.h"

namespace ae {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kStatusEvery = std::chrono::milliseconds(250);
constexpr auto kLogEvery = std::chrono::seconds(1);
constexpr auto kKeepUnused = std::chrono::hours(24 * 14);
constexpr const char* kFolder = ".animator";

fs::path renders_folder(const fs::path& project) { return project / kFolder / "renders"; }

std::string text_sha256(const std::string& text) { return sha256_hex(std::as_bytes(std::span(text))); }

void write_text(const fs::path& path, const std::string& text) {
    if (!write_file_atomic(path, std::as_bytes(std::span(text)))) throw ExportError("E_IO", "Cannot write \"" + path_to_utf8(path) + "\". Is it open in another program, or the disk full?");
}

struct Chunk {
    std::string id;
    std::int64_t start_ms = 0;
    std::int64_t end_ms = 0;
    std::int64_t first = 0;  // Frame.
    std::int64_t count = 0;
    std::string content;  // Hash of everything drawn in it.
    std::string key;
    std::string state = "pending";
    std::string frames_hash;
};

// The status file, which other programs may read at any time (render_status.schema.json).
class Status {
public:
    Status(fs::path project, std::string id, const RenderRequest& request, const std::string& project_id) : project_(std::move(project)), id_(std::move(id)), log_(request.log) {
        const std::string now = utc_timestamp();
        value_ = {{"schema_version", "1.0"}, {"kind", "render_status"}, {"render_id", id_}, {"project_id", project_id}, {"profile", request.profile}, {"state", "compiling"}, {"frames_total", 0}, {"frames_done", 0},
                  {"started_at", now}, {"updated_at", now}, {"pid", own_process_id()}, {"chunks", Json::array()}, {"errors", Json::array()}, {"warnings", Json::array()}, {"outputs", Json::array()}};
        write();
    }
    fs::path folder() const { return renders_folder(project_) / id_; }

    void enter(const std::string& state) {
        value_["state"] = state;
        write();
        log();
    }
    void set(const char* field, Json value) { value_[field] = std::move(value); }
    void chunks(const std::vector<Chunk>& chunks) {
        value_["chunks"] = Json::array();
        for (const Chunk& chunk : chunks) {
            if (chunk.key.empty()) continue;
            Json item = {{"id", chunk.id}, {"cache_key", chunk.key}, {"state", chunk.state}, {"first_frame", chunk.first}, {"frame_count", chunk.count}};
            if (!chunk.frames_hash.empty()) {
                item["frames_hash"] = chunk.frames_hash;
                item["segment"] = std::string(kFolder) + "/cache/segments/" + chunk.key + ".mp4";
            }
            value_["chunks"].push_back(std::move(item));
        }
        write();
    }
    // Called for every frame; writes only when enough time has passed. Throws if the render was cancelled.
    void frames_done(std::int64_t count) {
        value_["frames_done"] = count;
        const auto now = Clock::now();
        if (now - written_ >= kStatusEvery) {
            check_cancelled();
            write();
        }
        if (now - logged_ >= kLogEvery) log();
    }
    void check_cancelled() const {
        std::error_code error;
        if (fs::exists(folder() / "cancel", error)) throw ExportError("E_CANCELLED", "The render was cancelled. Finished chunks are kept.");
    }

private:
    void write() {
        value_["updated_at"] = utc_timestamp();
        written_ = Clock::now();
        const std::string text = value_.dump(2) + "\n";
        // If this fails, because another program holds the file, the next update makes up for it.
        write_file_atomic(folder() / "status.json", std::as_bytes(std::span(text)));
    }
    void log() {
        logged_ = Clock::now();
        if (log_) log_({{"level", "info"}, {"event", "render.progress"}, {"render_id", id_}, {"state", value_["state"]}, {"frames_done", value_["frames_done"]}, {"frames_total", value_["frames_total"]}});
    }

    fs::path project_;
    std::string id_;
    std::function<void(const Json&)> log_;
    Json value_;
    Clock::time_point written_;
    Clock::time_point logged_;
};

// Runs `make` for 0 to count - 1 on several threads and hands the results to `take` on this one, in order.
// Only a few results wait at a time.
template <typename Make, typename Take>
void in_order(std::int64_t count, int workers, const Make& make, const Take& take) {
    using Made = decltype(make(std::int64_t{0}));
    std::mutex mutex;
    std::condition_variable changed;
    std::map<std::int64_t, Made> ready;
    std::int64_t next = 0;
    std::int64_t taken = 0;
    bool stop = false;
    std::exception_ptr error;
    std::vector<std::thread> pool;
    const auto work = [&] {
        const GraphicsThread uses_graphics;
        for (;;) {
            std::int64_t turn = 0;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return stop || next >= count || next < taken + 2 * workers; });
                if (stop || next >= count) return;
                turn = next++;
            }
            try {
                Made made = make(turn);
                const std::scoped_lock lock(mutex);
                ready.emplace(turn, std::move(made));
            } catch (...) {
                const std::scoped_lock lock(mutex);
                if (!error) error = std::current_exception();
                stop = true;
            }
            changed.notify_all();
        }
    };
    for (int i = 0; i < workers; ++i) pool.emplace_back(work);
    try {
        for (std::int64_t i = 0; i < count; ++i) {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return error || ready.contains(i); });
            if (error) break;
            Made made = std::move(ready.extract(i).mapped());
            taken = i + 1;
            lock.unlock();
            changed.notify_all();
            take(i, std::move(made));
        }
    } catch (...) {
        const std::scoped_lock lock(mutex);
        if (!error) error = std::current_exception();
    }
    {
        const std::scoped_lock lock(mutex);
        stop = true;
    }
    changed.notify_all();
    for (std::thread& thread : pool) thread.join();
    if (error) std::rethrow_exception(error);
}

// Finished segments of one project.
class SegmentCache {
public:
    explicit SegmentCache(fs::path folder) : folder_(std::move(folder)) {
        std::error_code error;
        fs::create_directories(folder_, error);
        const auto now = fs::file_time_type::clock::now();
        for (const auto& entry : fs::directory_iterator(folder_, error)) {
            const std::string name = path_to_utf8(entry.path().filename());
            // Left by a render that was killed: <key>.<process>.part
            bool remove = name.ends_with(".part") && !process_is_running(std::atoi(name.c_str() + std::min(name.size(), name.find('.') + 1)));
            std::error_code ignored;
            if (!remove && now - entry.last_write_time(ignored) > kKeepUnused) remove = !ignored;
            if (remove) fs::remove(entry.path(), ignored);
        }
    }
    fs::path file(const std::string& key) const { return folder_ / (key + ".mp4"); }
    fs::path unfinished(const std::string& key) const { return folder_ / (key + "." + std::to_string(own_process_id()) + ".part"); }

    // The hash of the frames in a segment, if it is there and undamaged.
    std::optional<std::string> find(const std::string& key, std::int64_t frames) const {
        const auto note = read_file(note_file(key));
        const auto video = note ? read_file(file(key)) : std::nullopt;
        if (!video) return std::nullopt;
        const Json value = Json::parse(as_text(*note), nullptr, false);
        if (!value.is_object() || value.value("frames", Json()) != frames || value.value("sha256", Json()) != sha256_hex(*video) || !value.value("frames_hash", Json()).is_string()) return std::nullopt;
        std::error_code error;
        for (const fs::path& used : {note_file(key), file(key)}) fs::last_write_time(used, fs::file_time_type::clock::now(), error);
        return value["frames_hash"].get<std::string>();
    }
    // Turns the unfinished file into the segment. The note comes last, so a segment without one is not used.
    void keep(const std::string& key, std::int64_t frames, const std::string& frames_hash) const {
        const auto video = read_file(unfinished(key));
        std::error_code error;
        if (video) fs::rename(unfinished(key), file(key), error);
        if (!video || error) throw ExportError("E_IO", "Cannot save a finished chunk in \"" + path_to_utf8(folder_) + "\".");
        write_text(note_file(key), Json{{"frames", frames}, {"frames_hash", frames_hash}, {"sha256", sha256_hex(*video)}}.dump(2) + "\n");
    }
    void forget(const std::string& key) const {
        std::error_code error;
        fs::remove(note_file(key), error);
        fs::remove(file(key), error);
    }

private:
    fs::path note_file(const std::string& key) const { return folder_ / (key + ".json"); }
    fs::path folder_;
};

int choose_workers(int wanted) {
    if (wanted > 0) return std::min(wanted, 64);
    return std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 16);
}

std::string new_render_id(const fs::path& project, const std::string& profile) {
    const auto now = std::chrono::system_clock::now();
    std::string stamp = utc_timestamp(now);
    std::erase_if(stamp, [](char c) { return c == '-' || c == ':' || c == 'Z'; });
    std::replace(stamp.begin(), stamp.end(), 'T', '_');
    char ms[8];
    std::snprintf(ms, sizeof ms, "%03d", static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000));
    stamp += ms;
    std::error_code error;
    for (int i = 1;; ++i) {
        std::string id = stamp + "_" + profile + (i > 1 ? "_" + std::to_string(i) : "");
        fs::create_directories(renders_folder(project), error);
        if (fs::create_directory(renders_folder(project) / id, error)) return id;
        if (error) throw ExportError("E_IO", "Cannot write to \"" + path_to_utf8(renders_folder(project)) + "\".");
    }
}

// Every preview keeps its number, so that two versions can be compared.
std::string preview_name(const fs::path& project, const std::string& chunk) {
    int last = 0;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(project / "previews", error)) {
        int number = 0;
        if (std::sscanf(path_to_utf8(entry.path().filename()).c_str(), "preview_%d", &number) == 1) last = std::max(last, number);
    }
    char text[32];
    std::snprintf(text, sizeof text, "previews/preview_%03d", last + 1);
    return text + (chunk.empty() ? "" : "_" + chunk);
}

class Job {
public:
    Job(const Renderer& renderer, const ValidProject& valid, const Library& library, const RenderRequest& request, Diagnostics& diagnostics)
        : renderer_(renderer), project_(renderer.project()), valid_(valid), library_(library), request_(request), diagnostics_(diagnostics), folder_(valid.files.folder), profile_(*find_profile(request.profile)),
          format_(format_of(profile_, project_.width, project_.height, project_.fps)), workers_(choose_workers(request.workers)), cache_(folder_ / kFolder / "cache" / "segments"),
          status_(folder_, new_render_id(folder_, request.profile), request, project_.id) {
        format_.filtered = !project_.filters.empty() && renderer.gpu();
    }

    RenderReport run() {
        if (request_.started) request_.started(path_to_utf8(status_.folder().filename()));
        try {
            return make();
        } catch (const ExportError& error) {
            fail(error.code, error.what());
            throw;
        } catch (const GpuError& error) {
            fail("E_GPU", error.what());
            throw;
        } catch (const std::exception& error) {
            fail("E_INTERNAL", error.what());
            throw;
        }
    }

private:
    void fail(const std::string& code, const std::string& message) {
        std::error_code error;
        for (const Chunk& chunk : chunks_)
            if (!chunk.key.empty()) fs::remove(cache_.unfinished(chunk.key), error);
        for (Chunk& chunk : chunks_)
            if (chunk.state == "rendering") chunk.state = "failed";
        Diagnostic problem;
        problem.code = code;
        problem.message = message;
        status_.set("errors", Json::array({problem.to_json()}));
        status_.chunks(chunks_);
        status_.enter(code == "E_CANCELLED" ? "cancelled" : "failed");
    }

    RenderReport make() {
        const auto begun = Clock::now();
        const auto seconds = [&](Clock::time_point since) { return std::round(std::chrono::duration<double>(Clock::now() - since).count() * 100.0) / 100.0; };
        choose_chunks();
        const Ffmpeg ffmpeg(request_.ffmpeg, library_.home(), status_.folder());
        read_contents();
        const double compared = seconds(begun);

        status_.enter("mixing");
        const MixedSound mixed = mix_project(valid_, library_, diagnostics_);

        std::string encoder = ffmpeg.choose_encoder(request_.encoder, profile_, request_.graphics, folder_ / kFolder / "cache" / "encoder.json");
        const auto drawing = Clock::now();
        try {
            draw(ffmpeg, encoder);
        } catch (const ExportError& error) {
            if (error.code != "E_FFMPEG" || encoder == "libx264") throw;
            // One video uses one encoder, so everything is encoded again.
            diagnostics_.add("W_ENCODER_FALLBACK", "The video encoder " + encoder + " failed, so the CPU encoded the whole video instead. " + error.what());
            encoder = "libx264";
            draw(ffmpeg, encoder);
        }
        const double drawn = seconds(drawing);

        status_.enter("encoding");
        const std::int64_t first = chunks_.front().first;
        const std::int64_t count = chunks_.back().first + chunks_.back().count - first;
        const Sound part = sound_of(mixed.sound, first, count);
        const fs::path sound = status_.folder() / "sound.wav";
        const fs::path unfinished = status_.folder() / "video.mp4";
        if (!write_file_atomic(sound, encode_wav(part))) throw ExportError("E_IO", "Cannot write the sound of the video. Is the disk full?");
        std::vector<fs::path> segments;
        for (const Chunk& chunk : chunks_)
            if (chunk.count > 0) segments.push_back(cache_.file(chunk.key));
        ffmpeg.join(segments, sound, unfinished);

        status_.enter("verifying");
        status_.check_cancelled();
        const std::string wanted_profile = request_.profile == "final" ? "High" : "";
        const Json streams = ffmpeg.verify(unfinished, format_, count, wanted_profile, static_cast<double>(part.frames()) * 1000.0 / kSampleRate);

        const bool finished = request_.profile == "final" && request_.chunk.empty();
        const std::string name = finished ? "final/video" : preview_name(folder_, request_.chunk);
        RenderReport report;
        report.render_id = status_.folder().filename().string();
        std::error_code error;
        fs::remove(sound, error);
        fs::create_directories((folder_ / name).parent_path(), error);
        fs::rename(unfinished, folder_ / (name + ".mp4"), error);
        if (error) throw ExportError("E_IO", "Cannot write \"" + name + ".mp4\". Is it open in another program?");
        add_output(report, "video", name + ".mp4");
        if (request_.chunk.empty()) {
            if (!write_file_atomic(folder_ / "audio" / "mix.wav", encode_wav(mixed.sound))) throw ExportError("E_IO", "Cannot write \"audio/mix.wav\".");
            add_output(report, "audio", "audio/mix.wav");
            if (valid_.files.project.value()["export"]["subtitles"].get<bool>()) {
                const auto cues = subtitle_cues(valid_);
                for (const char* kind : {".srt", ".vtt"}) fs::remove(folder_ / (name + kind), error);  // Of an earlier render.
                if (!cues.empty()) {
                    write_text(folder_ / (name + ".srt"), to_srt(cues));
                    write_text(folder_ / (name + ".vtt"), to_vtt(cues));
                    add_output(report, "subtitle", name + ".srt");
                    add_output(report, "subtitle", name + ".vtt");
                }
            }
        }

        std::int64_t reused = 0;
        for (const Chunk& chunk : chunks_)
            if (chunk.state == "cached") reused += chunk.count;
        report.data = {{"profile", request_.profile},
                       {"width", format_.width},
                       {"height", format_.height},
                       {"fps", {{"num", format_.fps.num}, {"den", format_.fps.den}}},
                       {"frames", count},
                       {"frames_reused", reused},
                       {"video_encoder", encoder},
                       {"ffmpeg", ffmpeg.version()},
                       {"renderer", request_.renderer},
                       {"workers", workers_},
                       {"streams", streams},
                       {"seconds", {{"comparing", compared}, {"drawing_and_encoding", drawn}, {"all", seconds(begun)}}},
                       {"audio", describe_mix(mixed)}};
        report.data["chunks"] = Json::array();
        for (const Chunk& chunk : chunks_) report.data["chunks"].push_back({{"id", chunk.id}, {"state", chunk.state}, {"first_frame", chunk.first}, {"frame_count", chunk.count}, {"frames_hash", chunk.frames_hash}});
        Json warnings = Json::array();
        for (const Diagnostic& warning : diagnostics_.warnings()) warnings.push_back(warning.to_json());
        status_.set("warnings", std::move(warnings));
        status_.set("outputs", report.outputs);
        status_.enter("completed");
        return report;
    }

    void choose_chunks() {
        // A frame belongs to the chunk whose [start, end) contains its time, so a chunk starts at the first frame not before it.
        const auto first_frame = [&](std::int64_t ms) { return frame_count(ms, project_.fps); };
        std::vector<std::string> names;
        for (const Json& item : valid_.files.timeline.value()["chunks"]) {
            Chunk chunk;
            chunk.id = item["id"].get<std::string>();
            chunk.start_ms = static_cast<std::int64_t>(item["start_ms"].get<double>());
            chunk.end_ms = static_cast<std::int64_t>(item["end_ms"].get<double>());
            chunk.first = first_frame(chunk.start_ms);
            chunk.count = first_frame(chunk.end_ms) - chunk.first;
            names.push_back(chunk.id);
            if (request_.chunk.empty() || request_.chunk == chunk.id) chunks_.push_back(std::move(chunk));
        }
        for (const std::string& wanted : {request_.chunk, request_.redo})
            if (!wanted.empty() && std::find(names.begin(), names.end(), wanted) == names.end()) {
                const std::string close = closest_match(wanted, names);
                throw ExportError("E_REF_UNKNOWN", "The timeline has no chunk called \"" + wanted + "\"." + (close.empty() ? "" : " Use \"" + close + "\"."));
            }
        for (const Chunk& chunk : chunks_) total_ += chunk.count;
        if (total_ == 0) throw ExportError("E_CHUNK_COVERAGE", "This chunk is too short to hold a frame.");
        status_.set("frames_total", total_);
    }

    void read_contents() {
        const std::int64_t longest = 3 * static_cast<std::int64_t>(format_.fps.num) / (2 * static_cast<std::int64_t>(format_.fps.den));  // 1.5 s.
        std::string last;
        std::int64_t same = 0;
        for (Chunk& chunk : chunks_) {
            std::string all;
            const auto take = [&](std::int64_t i, std::string hash) {
                same = hash == last ? same + 1 : 0;
                if (same == longest + 1) {
                    Diagnostic still{.code = "W_LONG_STILL", .message = "The picture does not change for more than 1.5 seconds.", .file = {}, .pointer = {}, .object_id = {}, .chunk_id = chunk.id, .clip_id = {}, .time_ms = {}, .allowed_values = {}, .suggestion = "Add movement, such as a slow zoom_to of the camera."};
                    still.time_ms = (chunk.first + i - same) * 1000 * format_.fps.den / format_.fps.num;
                    diagnostics_.add(std::move(still));
                }
                all += hash + "\n";
                last = std::move(hash);
            };
            in_order(chunk.count, workers_, [&](std::int64_t i) { return renderer_.content_hash(chunk.first + i, format_.width, format_.height); }, take);
            chunk.content = text_sha256(all);
            status_.check_cancelled();
        }
    }

    std::string key_of(const Chunk& chunk, const std::string& ffmpeg, const std::string& encoder) const {
        static const std::string engine = [] {
            const auto bytes = read_file(executable_path());
            return bytes ? sha256_hex(*bytes) : throw ExportError("E_IO", "The engine cannot read its own program file.");
        }();
        Json key = Json{engine, request_.renderer, ffmpeg, encoder, profile_.name, format_.width, format_.height, format_.fps.num, format_.fps.den, chunk.count, chunk.content};
        // Strokes that move depend on the time in the whole video, and not only on what is shown.
        if (!project_.filters.empty()) {
            key.push_back(chunk.first);
            for (const Filter filter : project_.filters) key.push_back(static_cast<int>(filter));
        }
        return text_sha256(key.dump());
    }

    void draw(const Ffmpeg& ffmpeg, const std::string& encoder) {
        std::int64_t done = 0;
        for (Chunk& chunk : chunks_) {
            chunk.key = key_of(chunk, ffmpeg.version(), encoder);
            chunk.frames_hash.clear();
            chunk.state = "pending";
            if (chunk.id == request_.redo) cache_.forget(chunk.key);
            if (const auto hash = chunk.count > 0 ? cache_.find(chunk.key, chunk.count) : std::nullopt) {
                chunk.frames_hash = *hash;
                chunk.state = "cached";
                done += chunk.count;
            }
        }
        status_.set("frames_done", done);
        status_.chunks(chunks_);
        status_.enter("rendering");
        for (Chunk& chunk : chunks_) {
            if (chunk.state == "cached") continue;
            if (chunk.count > 0) draw_chunk(ffmpeg, encoder, chunk, done);
            chunk.state = "completed";
            status_.chunks(chunks_);
        }
    }

    void draw_chunk(const Ffmpeg& ffmpeg, const std::string& encoder, Chunk& chunk, std::int64_t& done) {
        status_.check_cancelled();
        chunk.state = "rendering";
        status_.chunks(chunks_);
        struct Frame {
            std::vector<std::byte> pixels;
            std::string hash;
        };
        std::string hashes;
        const fs::path target = cache_.unfinished(chunk.key);
        Process process = ffmpeg.encode(encoder, profile_, format_, target);
        bool reading = true;
        try {
            in_order(
                chunk.count, workers_,
                [&](std::int64_t i) {
                    Frame frame;
                    frame.pixels = frame_pixels(renderer_.render(chunk.first + i, format_.width, format_.height));
                    frame.hash = xxh128_hex(frame.pixels);
                    return frame;
                },
                [&](std::int64_t, Frame frame) {
                    reading = process.write(frame.pixels);
                    if (!reading) throw ExportError("E_FFMPEG", "FFmpeg stopped before the last frame, without giving a reason.");
                    hashes += frame.hash + "\n";
                    status_.frames_done(++done);
                });
        } catch (const ExportError&) {
            if (!reading) ffmpeg.finish(std::move(process));  // Throws the real reason, if there is one.
            throw;
        }
        ffmpeg.finish(std::move(process));
        ffmpeg.verify(target, format_, chunk.count, "", std::nullopt);
        chunk.frames_hash = text_sha256(hashes);
        cache_.keep(chunk.key, chunk.count, chunk.frames_hash);
    }

    // The part of the mix that belongs to some frames. It ends with the last frame, padded with silence if need be.
    Sound sound_of(const Sound& all, std::int64_t first, std::int64_t count) const {
        const auto at = [&](std::int64_t frame) { return static_cast<std::size_t>(frame * project_.fps.den * kSampleRate / project_.fps.num) * 2; };
        Sound out;
        const std::size_t from = std::min(at(first), all.samples.size());
        const std::size_t to = std::min(at(first + count), all.samples.size());
        out.samples.assign(all.samples.begin() + static_cast<std::ptrdiff_t>(from), all.samples.begin() + static_cast<std::ptrdiff_t>(to));
        out.samples.resize(at(first + count) - at(first), 0.0f);
        return out;
    }

    void add_output(RenderReport& report, const char* kind, const std::string& name) const {
        const auto bytes = read_file(folder_ / name);
        if (!bytes) throw ExportError("E_IO", "\"" + name + "\" disappeared while it was being made.");
        report.outputs.push_back({{"kind", kind}, {"path", name}, {"bytes", bytes->size()}, {"sha256", sha256_hex(*bytes)}});
    }

    const Renderer& renderer_;
    const CompiledProject& project_;
    const ValidProject& valid_;
    const Library& library_;
    const RenderRequest& request_;
    Diagnostics& diagnostics_;
    fs::path folder_;
    const Profile& profile_;
    PictureFormat format_;
    int workers_;
    SegmentCache cache_;
    Status status_;
    std::vector<Chunk> chunks_;
    std::int64_t total_ = 0;
};

// IDs come from outside, so they must not lead out of the folder.
bool is_render_id(const std::string& id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '_'; });
}

}  // namespace

MixedSound mix_project(const ValidProject& valid, const Library& library, Diagnostics& diagnostics, bool sounds, bool music) {
    auto plan = plan_mix(valid, library, diagnostics);
    if (!plan) throw ExportError("E_ASSET_FORMAT", "The sound cannot be mixed: " + diagnostics.errors().front().message);
    if (!sounds) plan->sounds.clear();
    if (!music) plan->music.clear();
    MixedSound out = mix(*plan);
    if (!out.silent && out.limiter_db < -9.0)
        diagnostics.add("W_AUDIO_CLIPPING", "The limiter turns the sound down by up to " + std::to_string(std::lround(-out.limiter_db)) + " dB, which can be heard. Lower the loudest sounds.");
    if (!out.silent && std::fabs(out.loudness_lufs - plan->loudness_lufs) > 1.0)
        diagnostics.add("W_LOUDNESS", "The sound is " + std::to_string(std::lround(out.loudness_lufs)) + " LUFS, but the project asks for " + std::to_string(std::lround(plan->loudness_lufs)) + ".");
    return out;
}

Json describe_mix(const MixedSound& mixed) {
    if (mixed.silent) return {{"silent", true}};
    const auto rounded = [](double value) { return std::round(value * 100.0) / 100.0; };
    return {{"silent", false}, {"loudness_lufs", rounded(mixed.loudness_lufs)}, {"true_peak_db", rounded(mixed.true_peak_db)}, {"gain_db", rounded(mixed.gain_db)}, {"limiter_db", rounded(mixed.limiter_db)}};
}

RenderReport render_video(const Renderer& renderer, const ValidProject& valid, const Library& library, const RenderRequest& request, Diagnostics& diagnostics) {
    return Job(renderer, valid, library, request, diagnostics).run();
}

/// The status of a render. A render that is just starting has none yet, and on Windows it cannot be opened in the moment it is replaced, so this waits a little.
static std::optional<std::vector<std::byte>> read_status(const fs::path& folder) {
    std::error_code error;
    for (int wait_ms = 5;; wait_ms *= 2) {
        if (auto bytes = read_file(folder / "status.json")) return bytes;
        if (wait_ms > 80 || !fs::is_directory(folder, error)) return std::nullopt;
        std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    }
}

std::optional<RenderState> inspect_render(const fs::path& project, const std::string& render_id) {
    std::string id = render_id;
    if (id.empty())
        if (const auto all = list_renders(project); !all.empty()) id = all.back();
    if (!is_render_id(id)) return std::nullopt;
    const auto bytes = read_status(renders_folder(project) / id);
    if (!bytes) return std::nullopt;
    RenderState out{Json::parse(as_text(*bytes), nullptr, false), false};
    if (!out.status.is_object()) return std::nullopt;
    const std::string state = out.status.value("state", "");
    out.running = state != "completed" && state != "failed" && state != "cancelled" && process_is_running(out.status.value("pid", 0));
    return out;
}

std::vector<std::string> list_renders(const fs::path& project) {
    std::vector<std::string> out;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(renders_folder(project), error)) out.push_back(path_to_utf8(entry.path().filename()));
    std::sort(out.begin(), out.end());  // They start with the time.
    return out;
}

bool cancel_render(const fs::path& project, const std::string& render_id) {
    const auto state = inspect_render(project, render_id);
    if (!state || !state->running) return false;
    return write_file_atomic(renders_folder(project) / state->status["render_id"].get<std::string>() / "cancel", {});
}

}  // namespace ae
