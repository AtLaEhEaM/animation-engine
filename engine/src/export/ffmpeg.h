// Everything the engine asks of FFmpeg and FFprobe, which run as separate programs.
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/files.h"
#include "core/json_doc.h"
#include "core/time.h"
#include "export/process.h"

namespace ae {

// Why a render stopped, with one of the codes of SPEC.md section 10.4.
struct ExportError : std::runtime_error {
    ExportError(std::string code_, const std::string& message) : std::runtime_error(message), code(std::move(code_)) {}
    std::string code;
};

struct Profile {
    const char* name;
    int divisor;  // Of the canvas size.
    int crf;
    const char* preset;
};
// Nothing if there is no such profile.
const Profile* find_profile(const std::string& name);

struct PictureFormat {
    int width = 0;
    int height = 0;
    FrameRate fps;
    bool filtered = false;  // With a filter, so that there is fine detail everywhere.
};
PictureFormat format_of(const Profile& profile, double canvas_width, double canvas_height, FrameRate fps);

class Ffmpeg {
public:
    // `program` is what the user named, or empty to look in <home>/tools/ffmpeg/bin and then on the PATH. FFprobe
    // is the one beside it. What the programs print goes to `scratch`. Throws ExportError.
    Ffmpeg(const std::string& program, const fs::path& home, fs::path scratch);

    const std::string& version() const { return version_; }

    // The encoder to use when the user wants `wanted`, which may be "auto". Answers of a test on this computer are
    // kept in `cache` for this FFmpeg and `graphics`, the card and its driver. Throws if a named one does not work.
    std::string choose_encoder(const std::string& wanted, const Profile& profile, const std::string& graphics, const fs::path& cache) const;

    // Starts encoding raw bgr0 frames from its input into `target`.
    Process encode(const std::string& encoder, const Profile& profile, const PictureFormat& format, const fs::path& target) const;
    // Ends it. Throws if FFmpeg failed.
    void finish(Process process) const;

    // Joins segments without touching their frames and adds the sound.
    void join(const std::vector<fs::path>& segments, const fs::path& sound, const fs::path& target) const;

    // Checks what is in a file and gives FFprobe's report. Throws E_VERIFY if anything is not as expected.
    Json verify(const fs::path& file, const PictureFormat& format, std::int64_t frames, const std::string& encoder_profile, std::optional<double> sound_ms) const;

private:
    void run(const fs::path& program, const std::vector<std::string>& arguments) const;
    bool works(const std::string& encoder, const Profile& profile) const;

    fs::path ffmpeg_;
    fs::path ffprobe_;
    fs::path scratch_;
    std::string version_;
};

}  // namespace ae
