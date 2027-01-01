#include "export/ffmpeg.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <numeric>

#include "core/hash.h"

namespace ae {
namespace {

constexpr Profile kProfiles[] = {{"draft", 3, 30, "ultrafast"}, {"preview", 2, 26, "veryfast"}, {"final", 1, 16, "slow"}};
constexpr const char* kEncoders[] = {"h264_nvenc", "h264_amf", "h264_qsv", "libx264"};  // In the order "auto" tries them.

#ifdef _WIN32
constexpr const char* kSuffix = ".exe";
constexpr char kPathSeparator = ';';
#else
constexpr const char* kSuffix = "";
constexpr char kPathSeparator = ':';
#endif

fs::path find_program(const std::string& wanted, const fs::path& home) {
    std::error_code error;
    if (!wanted.empty()) {
        const fs::path path = fs::absolute(path_from_utf8(wanted), error);
        if (!fs::is_regular_file(path, error)) throw ExportError("E_FFMPEG", "There is no FFmpeg at \"" + wanted + "\".");
        return path;
    }
    const std::string name = std::string("ffmpeg") + kSuffix;
    if (const fs::path own = home / "tools" / "ffmpeg" / "bin" / name; fs::is_regular_file(own, error)) return fs::absolute(own, error);
#ifdef _WIN32
    const wchar_t* list = _wgetenv(L"PATH");
    const std::string folders = list ? path_to_utf8(fs::path(list)) : "";
#else
    const char* list = std::getenv("PATH");
    const std::string folders = list ? list : "";
#endif
    for (std::size_t from = 0; from < folders.size();) {
        const std::size_t to = std::min(folders.find(kPathSeparator, from), folders.size());
        const fs::path folder = path_from_utf8(folders.substr(from, to - from));
        from = to + 1;
        if (folder.is_absolute() && fs::is_regular_file(folder / name, error)) return folder / name;
    }
    throw ExportError("E_FFMPEG", "FFmpeg is not installed. Run \"python tools/get_ffmpeg.py\" in the engine's folder, or pass --ffmpeg <path>.");
}

std::string rate_text(FrameRate fps) {
    const std::int64_t divisor = std::gcd(fps.num, fps.den);
    return std::to_string(fps.num / divisor) + "/" + std::to_string(fps.den / divisor);
}

std::vector<std::string> encoder_arguments(const std::string& encoder, const Profile& profile, const PictureFormat& picture) {
    const FrameRate fps = picture.fps;
    const std::string group = std::to_string(std::max<std::int64_t>(1, 2 * fps.num / fps.den));
    std::vector<std::string> out = {"-c:v", encoder, "-g", group};
    const auto add = [&](std::initializer_list<const char*> more) { out.insert(out.end(), more.begin(), more.end()); };
    // The hardware encoders have no CRF. tools/measure_encoders.py compares these settings with libx264.
    if (encoder == "h264_nvenc") add({"-preset", "p6", "-tune", "hq", "-rc", "vbr", "-cq", "15", "-b:v", "0", "-spatial-aq", "1", "-strict_gop", "1", "-bf", "2"});
    else if (encoder == "h264_amf") add({"-quality", "quality", "-rc", "cqp", "-qp_i", "15", "-qp_p", "17", "-bf", "0"});
    else if (encoder == "h264_qsv") add({"-preset", "slower", "-global_quality", "15", "-bf", "2"});
    else {
        out.insert(out.end(), {"-crf", std::to_string(profile.crf), "-preset", profile.preset, "-threads", "8"});
        add({"-x264-params", "open-gop=0"});
    }
    if (std::string(profile.name) == "final") add({"-profile:v", "high"});
    // The strokes and dots of filters would fill any amount of data. The sites take at most 300 MB, and nobody sees more.
    if (picture.filtered && (encoder == "libx264" || encoder == "h264_nvenc")) add({"-maxrate", "20M", "-bufsize", "40M"});
    // H.264 stores two bits per colour for each four pixels. Hardware encoders want the same data as nv12.
    const std::string format = encoder == "libx264" ? "yuv420p" : "nv12";
    out.insert(out.end(), {"-vf", "scale=in_range=pc:out_range=tv:out_color_matrix=bt709:flags=bicubic+accurate_rnd+full_chroma_int,format=" + format +
                               ",setparams=range=tv:color_primaries=bt709:color_trc=bt709:colorspace=bt709"});  // FFmpeg 8 takes them from the pictures.
    add({"-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709", "-color_range", "tv"});
    return out;
}

std::string tail_of(const fs::path& file) {
    const auto bytes = read_file(file);
    std::string text = bytes ? std::string(as_text(*bytes)) : "";
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    if (text.size() > 600) text = "..." + text.substr(text.size() - 600);
    return text.empty() ? "It gave no reason." : "It said: " + text;
}

}  // namespace

const Profile* find_profile(const std::string& name) {
    const auto* found = std::find_if(std::begin(kProfiles), std::end(kProfiles), [&](const Profile& profile) { return name == profile.name; });
    return found == std::end(kProfiles) ? nullptr : found;
}

PictureFormat format_of(const Profile& profile, double canvas_width, double canvas_height, FrameRate fps) {
    const auto side = [&](double length) { return std::max(2, static_cast<int>(length / profile.divisor / 2.0 + 0.5) * 2); };  // H.264 wants even sizes.
    return {side(canvas_width), side(canvas_height), fps};
}

Ffmpeg::Ffmpeg(const std::string& program, const fs::path& home, fs::path scratch) : ffmpeg_(find_program(program, home)), scratch_(std::move(scratch)) {
    ffprobe_ = ffmpeg_.parent_path() / (std::string("ffprobe") + kSuffix);
    std::error_code error;
    if (!fs::is_regular_file(ffprobe_, error)) throw ExportError("E_FFMPEG", "There is no ffprobe beside \"" + path_to_utf8(ffmpeg_) + "\".");
    run(ffmpeg_, {"-hide_banner", "-version"});
    const auto printed = read_file(scratch_ / "tool.out");
    const std::string_view text = printed ? as_text(*printed) : "";
    version_ = std::string(text.substr(0, text.find_first_of("\r\n")));
    // The rest of the text names the build's options, which decide what it can encode.
    version_ += " #" + sha256_hex(std::as_bytes(std::span(text))).substr(0, 12);
}

void Ffmpeg::run(const fs::path& program, const std::vector<std::string>& arguments) const {
    std::string why_not;
    auto process = Process::start(program, arguments, scratch_ / "tool.out", scratch_ / "tool.log", false, why_not);
    if (!process) throw ExportError("E_FFMPEG", "\"" + path_to_utf8(program) + "\" does not start: " + why_not + ".");
    if (const int code = process->finish(); code != 0)
        throw ExportError("E_FFMPEG", path_to_utf8(program.stem()) + " failed with exit code " + std::to_string(code) + ". " + tail_of(scratch_ / "tool.log"));
}

bool Ffmpeg::works(const std::string& encoder, const Profile& profile) const {
    // Being listed by FFmpeg says nothing about the computer, so this encodes ten frames and reads them back.
    const PictureFormat format{1920, 1080, {30, 1}};
    const fs::path file = scratch_ / "encoder_test.mp4";
    std::vector<std::string> arguments = {"-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=30", "-frames:v", "10"};
    const auto more = encoder_arguments(encoder, profile, format);
    arguments.insert(arguments.end(), more.begin(), more.end());
    arguments.push_back(path_to_utf8(file));
    bool good = false;
    try {
        run(ffmpeg_, arguments);
        verify(file, format, 10, "High", std::nullopt);
        good = true;
    } catch (const ExportError&) {
    }
    std::error_code error;
    fs::remove(file, error);
    return good;
}

std::string Ffmpeg::choose_encoder(const std::string& wanted, const Profile& profile, const std::string& graphics, const fs::path& cache) const {
    // Small videos are encoded faster than a hardware encoder starts.
    if (std::string(profile.name) != "final" || wanted == "libx264") return "libx264";
    const std::string about = version_ + " | " + graphics;
    if (wanted != "auto") {
        if (!works(wanted, profile)) throw ExportError("E_FFMPEG", "The video encoder " + wanted + " does not work on this computer. " + tail_of(scratch_ / "tool.log"));
        return wanted;
    }
    if (const auto bytes = read_file(cache)) {
        const Json kept = Json::parse(as_text(*bytes), nullptr, false);
        if (kept.is_object() && kept.value("about", Json()) == about && std::find(std::begin(kEncoders), std::end(kEncoders), kept.value("encoder", Json())) != std::end(kEncoders)) return kept["encoder"].get<std::string>();
    }
    for (const char* encoder : kEncoders) {
        if (std::string(encoder) != "libx264" && !works(encoder, profile)) continue;
        const std::string text = Json{{"about", about}, {"encoder", encoder}}.dump(2) + "\n";
        write_file_atomic(cache, std::as_bytes(std::span(text)));  // If this fails, the next render tests again.
        return encoder;
    }
    return "libx264";
}

Process Ffmpeg::encode(const std::string& encoder, const Profile& profile, const PictureFormat& format, const fs::path& target) const {
    std::vector<std::string> arguments = {"-hide_banner", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "bgr0", "-video_size", std::to_string(format.width) + "x" + std::to_string(format.height),
                                          "-framerate", rate_text(format.fps), "-i", "pipe:0", "-an"};
    const auto more = encoder_arguments(encoder, profile, format);
    arguments.insert(arguments.end(), more.begin(), more.end());
    arguments.insert(arguments.end(), {"-f", "mp4", path_to_utf8(target)});
    std::string why_not;
    auto process = Process::start(ffmpeg_, arguments, scratch_ / "encoder.out", scratch_ / "encoder.log", true, why_not);
    if (!process) throw ExportError("E_FFMPEG", "\"" + path_to_utf8(ffmpeg_) + "\" does not start: " + why_not + ".");
    return std::move(*process);
}

void Ffmpeg::finish(Process process) const {
    if (const int code = process.finish(); code != 0)
        throw ExportError("E_FFMPEG", "FFmpeg stopped with exit code " + std::to_string(code) + " while encoding. " + tail_of(scratch_ / "encoder.log"));
}

void Ffmpeg::join(const std::vector<fs::path>& segments, const fs::path& sound, const fs::path& target) const {
    // The list names files beside it, so no path needs quoting.
    const fs::path list = segments.front().parent_path() / (path_to_utf8(scratch_.filename()) + ".txt");
    std::string text = "ffconcat version 1.0\n";
    for (const fs::path& segment : segments) text += "file " + path_to_utf8(segment.filename()) + "\n";
    if (!write_file_atomic(list, std::as_bytes(std::span(text)))) throw ExportError("E_IO", "Cannot write \"" + path_to_utf8(list) + "\".");
    std::error_code error;
    try {
        run(ffmpeg_, {"-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-f", "concat", "-i", path_to_utf8(list), "-i", path_to_utf8(sound), "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy", "-c:a", "aac", "-b:a", "192k",
                      "-movflags", "+faststart", "-f", "mp4", path_to_utf8(target)});
    } catch (...) {
        fs::remove(list, error);
        throw;
    }
    fs::remove(list, error);
}

Json Ffmpeg::verify(const fs::path& file, const PictureFormat& format, std::int64_t frames, const std::string& encoder_profile, std::optional<double> sound_ms) const {
    run(ffprobe_, {"-v", "error", "-count_packets", "-show_entries", "stream=codec_type,codec_name,profile,width,height,pix_fmt,r_frame_rate,avg_frame_rate,nb_read_packets,duration,color_space,color_primaries,color_transfer,color_range,sample_rate,channels",
                   "-of", "json", path_to_utf8(file)});
    const auto bytes = read_file(scratch_ / "tool.out");
    const Json report = bytes ? Json::parse(as_text(*bytes), nullptr, false) : Json();
    if (!report.is_object() || !report.contains("streams")) throw ExportError("E_VERIFY", "FFprobe cannot read the video that was just made.");
    Json video;
    Json audio;
    for (const Json& stream : report["streams"]) (stream.value("codec_type", "") == "video" ? video : audio) = stream;

    const auto expect = [](const Json& stream, const char* field, const std::string& wanted) {
        const Json found = stream.is_object() ? stream.value(field, Json()) : Json();
        const std::string text = found.is_string() ? found.get<std::string>() : found.dump();
        if (text != wanted) throw ExportError("E_VERIFY", std::string("The finished video is wrong: its ") + field + " is " + text + ", not " + wanted + ".");
    };
    expect(video, "codec_name", "h264");
    expect(video, "pix_fmt", "yuv420p");
    expect(video, "width", std::to_string(format.width));
    expect(video, "height", std::to_string(format.height));
    expect(video, "r_frame_rate", rate_text(format.fps));
    expect(video, "nb_read_packets", std::to_string(frames));
    for (const char* field : {"color_space", "color_primaries", "color_transfer"}) expect(video, field, "bt709");
    if (!encoder_profile.empty()) expect(video, "profile", encoder_profile);
    if (sound_ms) {
        expect(audio, "codec_name", "aac");
        const double found = std::strtod(audio.value("duration", "0").c_str(), nullptr) * 1000.0;
        if (std::fabs(found - *sound_ms) > 50.0)
            throw ExportError("E_VERIFY", "The finished video is wrong: its sound lasts " + std::to_string(std::llround(found)) + " ms, not " + std::to_string(std::llround(*sound_ms)) + ".");
    }
    return {{"video", video}, {"audio", audio}};
}

}  // namespace ae
