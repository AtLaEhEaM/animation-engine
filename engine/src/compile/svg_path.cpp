#include "compile/svg_path.h"

#include <charconv>
#include <cmath>

#include "compile/catalog.h"

namespace ae {

std::optional<std::vector<PathCommand>> parse_svg_path(std::string_view text, std::string& problem) {
    std::vector<PathCommand> commands;
    std::size_t pos = 0;
    const auto skip = [&] {
        while (pos < text.size() && std::string_view(" ,\t\r\n").find(text[pos]) != std::string_view::npos) ++pos;
    };
    const auto fail = [&](std::string message) {
        problem = std::move(message) + " (character " + std::to_string(pos + 1) + " of the path)";
        return std::nullopt;
    };

    char kind = 0;
    for (skip(); pos < text.size(); skip()) {
        const char c = text[pos];
        const bool is_letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (is_letter) {
            if (std::string_view("MLCQZ").find(c) == std::string_view::npos)
                return fail(std::string("Unknown path command \"") + c + "\". Use the absolute commands M, L, C, Q and Z");
            kind = c;
            ++pos;
        } else if (kind == 0 || kind == 'Z') {
            return fail("Expected a path command");
        } else if (kind == 'M') {
            kind = 'L';  // As in SVG, further points after a move are lines.
        }
        if (commands.empty() && kind != 'M') return fail("A path must start with M");
        if (kind == 'Z') {
            commands.push_back({'Z', {}});
            continue;
        }
        PathCommand command{kind, {}};
        const int count = kind == 'C' ? 6 : kind == 'Q' ? 4 : 2;
        for (int i = 0; i < count; ++i) {
            skip();
            if (pos < text.size() && text[pos] == '+') ++pos;
            double number = 0.0;
            const auto [end, error] = std::from_chars(text.data() + pos, text.data() + text.size(), number);
            if (error != std::errc() || !std::isfinite(number))
                return fail(std::string("Command ") + kind + " needs " + std::to_string(count) + " numbers");
            if (std::fabs(number) > catalog::kMaxMagnitude) return fail("Numbers must stay between -1000000 and 1000000");
            command.v[i] = number;
            pos = static_cast<std::size_t>(end - text.data());
        }
        commands.push_back(command);
    }
    if (commands.size() < 2) return fail("A path needs at least two commands");
    return commands;
}

}  // namespace ae
