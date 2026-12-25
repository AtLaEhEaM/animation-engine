#include "export/subtitles.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace ae {
namespace {

constexpr std::size_t kLineLength = 42;
constexpr std::int64_t kLongestMs = 5000;
constexpr std::int64_t kLinger = 250;  // A cue stays a little after its last word, if nothing follows.

std::size_t characters(const std::string& text) {
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0u) != 0x80u; }));
}

bool ends_with_any(const std::string& word, const char* marks) {
    const auto last = word.find_last_not_of("\"')");
    return last != std::string::npos && std::string(marks).find(word[last]) != std::string::npos;
}

std::string clock(std::int64_t ms, char separator) {
    char text[40];
    std::snprintf(text, sizeof text, "%02lld:%02lld:%02lld%c%03lld", static_cast<long long>(ms / 3600000), static_cast<long long>(ms / 60000 % 60), static_cast<long long>(ms / 1000 % 60), separator, static_cast<long long>(ms % 1000));
    return text;
}

// One line if the words fit, otherwise two of about the same length. Nothing if they need more.
std::vector<std::string> wrap(const std::vector<std::string>& words) {
    const auto join = [&](std::size_t from, std::size_t to) {
        std::string out;
        for (std::size_t i = from; i < to; ++i) out += (i > from ? " " : "") + words[i];
        return out;
    };
    std::string whole = join(0, words.size());
    if (characters(whole) <= kLineLength || words.size() == 1) return {std::move(whole)};
    std::vector<std::string> best;
    std::size_t best_length = kLineLength + 1;
    for (std::size_t split = 1; split < words.size(); ++split) {
        std::vector<std::string> lines = {join(0, split), join(split, words.size())};
        if (const std::size_t length = std::max(characters(lines[0]), characters(lines[1])); length < best_length) {
            best_length = length;
            best = std::move(lines);
        }
    }
    return best;
}

}  // namespace

std::vector<SubtitleCue> subtitle_cues(const std::vector<SpokenWord>& words, std::int64_t start_ms) {
    std::vector<SubtitleCue> out;
    std::vector<std::string> open;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::int64_t end = start_ms + words[i].end_ms;
        open.push_back(words[i].text);
        auto lines = wrap(open);
        const bool full = lines.empty() || (open.size() > 1 && end - out.back().start_ms > kLongestMs);
        if (open.size() == 1 || full) {
            open = {words[i].text};
            lines = wrap(open);
            out.push_back({start_ms + words[i].start_ms, end, {}});
        }
        out.back().lines = std::move(lines);
        out.back().end_ms = end;
        if (ends_with_any(words[i].text, ".!?")) open.clear();
    }
    return out;
}

std::vector<SubtitleCue> subtitle_cues(const ValidProject& valid) {
    std::vector<SubtitleCue> out;
    for (const Json& line : valid.files.timeline.value()["audio"]["dialogue"]) {
        const auto id = line["id"].get<std::string>();
        const auto speech = valid.speech.find(id);
        if (speech == valid.speech.end()) continue;
        // The script has the punctuation; some voice providers leave it out of the words.
        std::vector<SpokenWord> words = speech->second.words;
        std::istringstream text(line["text"].get<std::string>());
        std::vector<std::string> written;
        for (std::string word; text >> word;) written.push_back(word);
        if (written.size() == words.size())
            for (std::size_t i = 0; i < words.size(); ++i) words[i].text = written[i];
        for (SubtitleCue& cue : subtitle_cues(words, valid.start_ms.at(id))) out.push_back(std::move(cue));
    }
    std::stable_sort(out.begin(), out.end(), [](const SubtitleCue& a, const SubtitleCue& b) { return a.start_ms < b.start_ms; });
    const auto total = static_cast<std::int64_t>(valid.files.timeline.value()["duration_ms"].get<double>());
    for (std::size_t i = 0; i < out.size(); ++i) out[i].end_ms = std::min(out[i].end_ms + kLinger, i + 1 < out.size() ? std::max(out[i].start_ms + 1, out[i + 1].start_ms) : total);
    return out;
}

std::string to_srt(const std::vector<SubtitleCue>& cues) {
    std::string out;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        out += std::to_string(i + 1) + "\n" + clock(cues[i].start_ms, ',') + " --> " + clock(cues[i].end_ms, ',') + "\n";
        for (const std::string& line : cues[i].lines) out += line + "\n";
        out += "\n";
    }
    return out;
}

std::string to_vtt(const std::vector<SubtitleCue>& cues) {
    std::string out = "WEBVTT\n\n";
    for (const SubtitleCue& cue : cues) {
        out += clock(cue.start_ms, '.') + " --> " + clock(cue.end_ms, '.') + "\n";
        for (const std::string& line : cue.lines)
            for (const char c : line + "\n") out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
        out += "\n";
    }
    return out;
}

}  // namespace ae
