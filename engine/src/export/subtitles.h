// Subtitles from the times of the spoken words.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "compile/project.h"

namespace ae {

struct SubtitleCue {
    std::int64_t start_ms = 0;
    std::int64_t end_ms = 0;
    std::vector<std::string> lines;  // One or two, of at most 42 characters unless a single word is longer.
};

std::vector<SubtitleCue> subtitle_cues(const ValidProject& valid);
// The same for one line that starts at `start_ms`.
std::vector<SubtitleCue> subtitle_cues(const std::vector<SpokenWord>& words, std::int64_t start_ms);

std::string to_srt(const std::vector<SubtitleCue>& cues);
std::string to_vtt(const std::vector<SubtitleCue>& cues);

}  // namespace ae
