// code.window and code.terminal.
#include <algorithm>
#include <array>
#include <set>

#include "core/easing.h"
#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kMono = "mono_regular";
constexpr const char* kUi = "inter_semibold";

enum class Kind { plain, keyword, type, text, number, comment, call, directive };

struct Token {
    std::size_t column = 0;  // In characters.
    std::string text;
    Kind kind = Kind::plain;
};
using CodeLine = std::vector<Token>;

const std::set<std::string>& words_of(const std::string& language, bool types) {
    static const std::map<std::string, std::array<std::set<std::string>, 2>> all = {
        {"cpp",
         {{{"alignas", "auto", "break", "case", "catch", "class", "co_await", "co_return", "co_yield", "const", "constexpr", "const_cast", "continue", "decltype", "default", "delete", "do",
            "dynamic_cast", "else", "enum", "explicit", "extern", "false", "final", "for", "friend", "goto", "if", "inline", "mutable", "namespace", "new", "noexcept", "nullptr", "operator",
            "override", "private", "protected", "public", "register", "reinterpret_cast", "requires", "return", "sizeof", "static", "static_assert", "static_cast", "struct", "switch", "template",
            "this", "thread_local", "throw", "true", "try", "typedef", "typename", "union", "using", "virtual", "volatile", "while", "concept", "consteval", "constinit"},
           {"bool", "char", "double", "float", "int", "long", "short", "signed", "unsigned", "void", "size_t", "string", "string_view", "vector", "map", "unordered_map", "unique_ptr", "shared_ptr",
            "weak_ptr", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "wchar_t", "optional", "array"}}}},
        {"c",
         {{{"break", "case", "const", "continue", "default", "do", "else", "enum", "extern", "for", "goto", "if", "inline", "register", "restrict", "return", "sizeof", "static", "struct", "switch",
            "typedef", "union", "volatile", "while", "NULL", "true", "false"},
           {"bool", "char", "double", "float", "int", "long", "short", "signed", "unsigned", "void", "size_t", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
            "FILE"}}}},
        {"python",
         {{{"False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from", "global", "if", "import",
            "in", "is", "lambda", "match", "case", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield"},
           {"int", "float", "str", "bool", "list", "dict", "set", "tuple", "bytes", "object", "self"}}}},
        {"json", {{{"true", "false", "null"}, {}}}},
        {"bash",
         {{{"if", "then", "else", "elif", "fi", "for", "while", "until", "do", "done", "case", "esac", "in", "function", "return", "export", "local", "readonly", "set", "exit", "source"},
           {"echo", "cd", "ls", "cat", "grep", "sed", "awk", "mkdir", "rm", "cp", "mv", "sudo", "git", "docker", "python", "g++", "make", "cmake"}}}},
        {"sql",
         {{{"SELECT", "FROM", "WHERE", "AND", "OR", "NOT", "INSERT", "INTO", "VALUES", "UPDATE", "SET", "DELETE", "CREATE", "TABLE", "INDEX", "DROP", "ALTER", "ADD", "PRIMARY", "KEY", "FOREIGN",
            "REFERENCES", "JOIN", "LEFT", "RIGHT", "INNER", "OUTER", "FULL", "ON", "AS", "GROUP", "BY", "ORDER", "HAVING", "LIMIT", "OFFSET", "DISTINCT", "UNION", "ALL", "NULL", "IS", "IN", "LIKE",
            "BETWEEN", "EXISTS", "CASE", "WHEN", "THEN", "ELSE", "END", "BEGIN", "COMMIT", "ROLLBACK", "ASC", "DESC", "DEFAULT", "UNIQUE", "WITH"},
           {"INT", "INTEGER", "BIGINT", "SMALLINT", "TEXT", "VARCHAR", "CHAR", "BOOLEAN", "DATE", "TIMESTAMP", "REAL", "NUMERIC", "SERIAL"}}}}};
    static const std::set<std::string> none;
    const auto found = all.find(language);
    return found == all.end() ? none : found->second[types ? 1 : 0];
}

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_digit(char c) { return c >= '0' && c <= '9'; }

// Splits code into coloured pieces, line by line. It knows words, strings, numbers and comments, not grammar.
std::vector<CodeLine> read_code(const std::string& source, const std::string& language) {
    std::string code;
    for (const char c : source) {
        if (c == '\t') code += "    ";
        else if (c != '\r') code += c;
    }
    const bool c_like = language == "cpp" || language == "c";
    const bool hashes = language == "python" || language == "bash";
    std::vector<CodeLine> out(1);
    std::size_t column = 0;
    const auto emit = [&](std::string_view text, Kind kind) {
        for (std::size_t from = 0; from <= text.size();) {
            const std::size_t to = std::min(text.find('\n', from), text.size());
            const std::string piece(text.substr(from, to - from));
            const std::size_t length = code_points(piece).size();
            if (piece.find_first_not_of(' ') != std::string::npos) out.back().push_back({column, piece, kind});
            column += length;
            if (to == text.size()) break;
            out.emplace_back();
            column = 0;
            from = to + 1;
        }
    };
    const auto starts = [&](std::size_t at, std::string_view with) { return std::string_view(code).substr(at, with.size()) == with; };
    for (std::size_t at = 0; at < code.size();) {
        const char c = code[at];
        std::size_t end = at + 1;
        Kind kind = Kind::plain;
        if (language == "text") {
            end = code.size();
        } else if (c_like && starts(at, "/*")) {
            const std::size_t close = code.find("*/", at + 2);
            end = close == std::string::npos ? code.size() : close + 2;
            kind = Kind::comment;
        } else if ((c_like && starts(at, "//")) || (hashes && c == '#') || (language == "sql" && starts(at, "--"))) {
            end = std::min(code.find('\n', at), code.size());
            kind = Kind::comment;
        } else if (c_like && c == '#') {
            while (end < code.size() && (is_letter(code[end]) || code[end] == ' ')) ++end;
            while (end > at + 1 && code[end - 1] == ' ') --end;
            kind = Kind::directive;
        } else if (c == '"' || (c == '\'' && language != "json" && language != "text")) {
            const std::string quote = language == "python" && at + 2 < code.size() && code[at + 1] == c && code[at + 2] == c ? std::string(3, c) : std::string(1, c);
            end = at + quote.size();
            while (end < code.size() && !starts(end, quote) && (quote.size() == 3 || code[end] != '\n')) end += code[end] == '\\' && end + 1 < code.size() && code[end + 1] != '\n' ? 2 : 1;
            if (end < code.size() && starts(end, quote)) end += quote.size();
            kind = Kind::text;
        } else if (is_digit(c)) {
            while (end < code.size() && (is_letter(code[end]) || is_digit(code[end]) || code[end] == '.' || (c_like && code[end] == '\'' && end + 1 < code.size() && is_digit(code[end + 1])))) ++end;
            kind = Kind::number;
        } else if (is_letter(c)) {
            while (end < code.size() && (is_letter(code[end]) || is_digit(code[end]))) ++end;
            std::string word = code.substr(at, end - at);
            if (language == "sql") std::transform(word.begin(), word.end(), word.begin(), [](char l) { return l >= 'a' && l <= 'z' ? static_cast<char>(l - 'a' + 'A') : l; });
            if (words_of(language, false).contains(word)) kind = Kind::keyword;
            else if (words_of(language, true).contains(word)) kind = Kind::type;
            else if (end < code.size() && code[end] == '(') kind = Kind::call;
        } else {
            // Everything up to the next thing that could be coloured, one whole character at least.
            while (end < code.size() && !is_letter(code[end]) && !is_digit(code[end]) && std::string_view("\"'#/-").find(code[end]) == std::string_view::npos) ++end;
        }
        emit(std::string_view(code).substr(at, end - at), kind);
        at = end;
    }
    return out;
}

Color color_of(Kind kind, const Theme& theme) {
    switch (kind) {
        case Kind::keyword: return Color{0xFFC792EAu};
        case Kind::type: return theme.accent;
        case Kind::text: return Color{0xFF9BD88Fu};
        case Kind::number: return Color{0xFFF2B872u};
        case Kind::comment: return theme.muted;
        case Kind::call: return Color{0xFFF3D27Au};
        case Kind::directive: return Color{0xFFC792EAu};
        case Kind::plain: break;
    }
    return theme.text;
}

std::size_t width_of(const CodeLine& line) { return line.empty() ? 0 : line.back().column + code_points(line.back().text).size(); }

// The first characters of a UTF-8 text.
std::string first_characters(const std::string& text, std::size_t count) {
    std::size_t at = 0;
    while (at < text.size() && count > 0) {
        ++at;
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0u) == 0x80u) ++at;
        --count;
    }
    return text.substr(0, at);
}

// The frame that both windows share.
struct WindowFrame {
    Box box;
    double header = 0.0;
    double font = 0.0;
    double pad = 0.0;

    Box body() const { return Box::of(box.left() + pad, box.top() + header + pad * 0.6, box.size.x - 2.0 * pad, box.size.y - header - pad * 1.2); }

    void draw(Sketch& s, const std::string& title, Color fill) const {
        const double radius = font * 0.4;
        s.part("", box);
        s.rect(box, radius, fill, s.theme.line);
        s.line({{box.left(), box.top() + header}, {box.right(), box.top() + header}}, s.theme.line, 2.0);
        const Color dots[] = {s.theme.danger, s.theme.warn, s.theme.ok};
        const double y = box.top() + header / 2.0;
        for (int i = 0; i < 3; ++i) s.ellipse({{box.left() + pad + font * (0.2 + 0.6 * i), y}, {font * 0.36, font * 0.36}}, dots[i]);
        s.fitted(title, {box.center.x, y}, kUi, font * 0.8, s.theme.muted, Sketch::Align::center, box.size.x - 2.0 * pad - font * 5.0);
        s.part("title", {{box.center.x, y}, {box.size.x, header}});
    }
};

// How much of something inside `area` is seen: it fades over half its height as it leaves.
double seen(const Box& box, const Box& area) {
    const double over = std::max(area.top() - box.top(), box.bottom() - area.bottom());
    return std::clamp(1.0 - (over - 0.02 * box.size.y) / (0.5 * box.size.y), 0.0, 1.0);
}

class CodeWindow : public Component {
public:
    explicit CodeWindow(const ComponentPlan& plan) {
        const Json& props = plan.props;
        const auto language = props["language"].get<std::string>();
        title_ = props["title"].get<std::string>();
        numbers_ = props["line_numbers"].get<bool>();

        std::vector<std::size_t> now;  // The lines there are, as indices into lines_.
        const auto add_lines = [&](const std::string& source) {
            std::vector<std::size_t> added;
            for (CodeLine& line : read_code(source, language)) {
                added.push_back(lines_.size());
                lines_.push_back({std::move(line), {}, {}});
            }
            return added;
        };
        now = add_lines(props["source"].get<std::string>());
        std::vector<std::vector<std::size_t>> versions = {now};
        std::vector<std::pair<const ComponentAction*, double>> scrolls = {{nullptr, 0.0}};  // What each version looks like, and its top line.
        double top = 0.0;

        for (const ComponentAction& action : plan.actions) {
            const auto range = [&](std::vector<std::size_t>& out) {
                const int from = int_of(action.params["from"]);
                const int to = action.params.contains("to") ? int_of(action.params["to"]) : from;
                if (from > to || to > static_cast<int>(now.size())) {
                    plan.wrong(&action, "E_PARAMS", "The window has lines 1 to " + std::to_string(now.size()) + " at this time. Lines " + std::to_string(from) + " to " + std::to_string(to) + " do not fit.");
                    return false;
                }
                out.assign(now.begin() + from - 1, now.begin() + to);
                return true;
            };
            std::vector<std::size_t> lines;
            if (action.name == "reveal_lines" && range(lines)) {
                for (std::size_t i = 0; i < lines.size(); ++i)
                    if (!lines_[lines[i]].reveal) lines_[lines[i]].reveal = stagger(action, i, lines.size());
            } else if (action.name == "type_lines" && range(lines)) {
                std::size_t total = 0;
                for (const std::size_t line : lines) total += width_of(lines_[line].tokens) + 1;
                std::size_t before = 0;
                for (const std::size_t line : lines) {
                    const std::size_t length = width_of(lines_[line].tokens) + 1;
                    const auto when = [&](std::size_t characters) { return action.start + (action.end - action.start) * static_cast<Ticks>(characters) / static_cast<Ticks>(total); };
                    if (!lines_[line].typed && !lines_[line].reveal) lines_[line].typed = Turnaround{when(before), when(before + length)};
                    before += length;
                }
            } else if (action.name == "highlight_lines" && range(lines)) {
                if (!marks_.empty()) marks_.back().end = std::min(marks_.back().end, action.start);
                marks_.push_back({{lines.begin(), lines.end()}, action.start, kNever});
            } else if (action.name == "clear_highlight") {
                if (!marks_.empty()) marks_.back().end = std::min(marks_.back().end, action.start);
            } else if (action.name == "scroll_to") {
                const int line = int_of(action.params["line"]);
                if (line > static_cast<int>(now.size())) {
                    plan.wrong(&action, "E_PARAMS", "The window has only " + std::to_string(now.size()) + " lines at this time.");
                    continue;
                }
                top = line - 1.0;
                versions.push_back(now);
                scrolls.emplace_back(&action, top);
            } else if (action.name == "replace_lines" && range(lines)) {
                const auto added = add_lines(action.params["source"].get<std::string>());
                const auto first = now.begin() + int_of(action.params["from"]) - 1;
                const auto after = now.erase(first, first + static_cast<std::ptrdiff_t>(lines.size()));
                now.insert(after, added.begin(), added.end());
                versions.push_back(now);
                scrolls.emplace_back(&action, top);
            }
        }

        // Sizes. The text shrinks if its longest line would not fit.
        std::size_t most = 1;
        std::size_t longest = 1;
        for (const auto& version : versions) most = std::max(most, version.size());
        for (const Line& line : lines_) longest = std::max(longest, width_of(line.tokens));
        digits_ = std::to_string(most).size();
        const double width = props["width"].get<double>();
        font_ = props["font_size"].get<double>();
        const double cells = static_cast<double>(longest) + 1.0 + (numbers_ ? static_cast<double>(digits_) + 1.5 : 0.0);
        frame_.pad = font_ * 0.6;
        font_ = std::min(font_, (width - 2.0 * frame_.pad) / cells / kAdvance);
        frame_.font = font_;
        frame_.header = font_ * 1.5;
        line_height_ = font_ * 1.45;
        const double wanted = static_cast<double>(most) * line_height_ + frame_.header + frame_.pad * 1.2;
        frame_.box = {{}, {width, props.contains("height") ? props["height"].get<double>() : wanted}};

        const Box body = frame_.body();
        const double fitting = std::max(1.0, (body.size.y + 0.05 * line_height_) / line_height_);
        for (std::size_t v = 0; v < versions.size(); ++v) {
            const double last_top = std::max(0.0, static_cast<double>(versions[v].size()) - static_cast<double>(static_cast<int>(fitting)));
            const double first = std::min(scrolls[v].second, last_top);
            Glide::Layout layout;
            for (std::size_t i = 0; i < versions[v].size(); ++i)
                layout.emplace(std::to_string(versions[v][i]), Box::of(body.left(), body.top() + (static_cast<double>(i) - first) * line_height_, body.size.x, line_height_));
            const ComponentAction* cause = scrolls[v].first;
            places_.add(cause ? cause->start : 0, cause ? cause->end : 0, std::move(layout));
            versions_.push_back({cause ? cause->start : 0, versions[v]});
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        frame_.draw(s, title_, blend(s.theme.background, s.theme.panel, 0.55));
        const Box body = frame_.body();
        const double outer = s.alpha;

        // Highlighted lines keep their strength, the others step back.
        double dimmed = 0.0;
        std::map<std::size_t, double> strong;
        for (const Mark& mark : marks_) {
            const double strength = eased(time, mark.start, mark.start + ticks_from_ms(250)) * (mark.end == kNever ? 1.0 : 1.0 - eased(time, mark.end, mark.end + ticks_from_ms(250)));
            if (strength <= 0.0) continue;
            dimmed = std::max(dimmed, strength);
            Box around;
            double visible = 0.0;
            for (const std::size_t line : mark.lines) {
                strong[line] = std::max(strong[line], strength);
                const Box box = places_.at(std::to_string(line), time);
                const double there = seen(box, body) * places_.shown(std::to_string(line), time);
                if (there <= 0.0) continue;
                around = visible > 0.0 ? Box::of(box.left(), std::min(around.top(), box.top()), box.size.x, std::max(around.bottom(), box.bottom()) - std::min(around.top(), box.top())) : box;
                visible = std::max(visible, there);
            }
            s.alpha = outer * strength * visible;
            around.size.x += frame_.pad;
            s.rect(around, font_ * 0.15, faded(s.theme.accent, 0.16));
            s.rect(Box::of(around.left(), around.top(), font_ * 0.12, around.size.y), 0.0, s.theme.accent);
        }

        const Version* version = &versions_.front();
        for (const Version& each : versions_)
            if (each.start <= time) version = &each;
        const double gutter = numbers_ ? (static_cast<double>(digits_) + 1.5) * font_ * kAdvance : 0.0;
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            const std::string key = std::to_string(i);
            const Line& line = lines_[i];
            const double there = places_.shown(key, time);
            const Box box = places_.at(key, time);
            const auto number = std::find(version->lines.begin(), version->lines.end(), i);
            const std::size_t shown_number = static_cast<std::size_t>(number - version->lines.begin()) + 1;
            if (number != version->lines.end()) s.part(numbered("line_", shown_number), box);
            const double visible = there * seen(box, body);
            if (visible <= 0.0) continue;
            const auto lit = strong.find(i);
            const double strength = 1.0 - 0.6 * dimmed * (1.0 - (lit == strong.end() ? 0.0 : lit->second));
            const double y = box.center.y;
            const bool begun = !line.typed || time >= line.typed->start;
            const double revealed = line.reveal ? eased(time, line.reveal->start, line.reveal->end) : 1.0;
            if (numbers_ && number != version->lines.end() && begun) {
                s.alpha = outer * visible * strength * revealed;
                s.text(std::to_string(shown_number), {box.left() + static_cast<double>(digits_) * font_ * kAdvance, y}, kMono, font_, blend(s.theme.line, s.theme.muted, 0.6), Sketch::Align::right);
            }
            if (!begun) continue;
            const double x = box.left() + gutter + (1.0 - revealed) * font_ * 0.6;
            const std::size_t length = width_of(line.tokens);
            const std::size_t typed = line.typed ? static_cast<std::size_t>(linear(time, line.typed->start, line.typed->end) * static_cast<double>(length + 1)) : length;
            s.alpha = outer * visible * strength * revealed;
            for (const Token& token : line.tokens)
                if (token.column < typed) s.text(first_characters(token.text, typed - token.column), {x + static_cast<double>(token.column) * font_ * kAdvance, y}, kMono, font_, color_of(token.kind, s.theme), Sketch::Align::left);
            if (line.typed && time < line.typed->end)
                s.rect(Box::of(x + static_cast<double>(std::min(typed, length)) * font_ * kAdvance + font_ * 0.05, y - font_ * 0.55, font_ * 0.1, font_ * 1.1), 0.0, s.theme.accent);
        }
        s.alpha = outer;
    }

private:
    static constexpr double kAdvance = 0.6;  // Width of every character of the code font.
    static constexpr Ticks kNever = INT64_MAX / 4;
    struct Line {
        CodeLine tokens;
        std::optional<Turnaround> reveal;
        std::optional<Turnaround> typed;
    };
    struct Mark {
        std::set<std::size_t> lines;
        Ticks start;
        Ticks end;
    };
    struct Version {
        Ticks start;
        std::vector<std::size_t> lines;
    };

    std::string title_;
    bool numbers_ = true;
    std::size_t digits_ = 1;
    double font_ = 0.0;
    double line_height_ = 0.0;
    WindowFrame frame_;
    std::vector<Line> lines_;
    std::vector<Mark> marks_;
    std::vector<Version> versions_;
    Glide places_;
};

class Terminal : public Component {
public:
    explicit Terminal(const ComponentPlan& plan) {
        const Json& props = plan.props;
        title_ = props["title"].get<std::string>();
        prompt_ = props["prompt"].get<std::string>();
        font_ = props["font_size"].get<double>();
        frame_.pad = font_ * 0.6;

        std::vector<std::size_t> now;
        const auto add_row = [&](Row row) {
            now.push_back(rows_.size());
            rows_.push_back(std::move(row));
        };
        struct Step {
            Ticks start;
            Ticks end;
            std::vector<std::size_t> rows;
            bool waiting;  // A prompt without a command stands below the rows.
        };
        std::vector<Step> steps;
        for (const Json& line : props["lines"]) add_row({line.get<std::string>(), false, {}});
        steps.push_back({0, 0, now, true});
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "type_command") {
                add_row({action.params["text"].get<std::string>(), true, Turnaround{action.start, action.end}});
                steps.push_back({action.start, action.start, now, false});
            } else if (action.name == "print_output") {
                const Json& lines = action.params["lines"];
                for (std::size_t i = 0; i < lines.size(); ++i) {
                    const Turnaround when = stagger(action, i, lines.size());
                    add_row({lines[i].get<std::string>(), false, when});
                    steps.push_back({when.start, when.end, now, i + 1 == lines.size()});
                }
            } else if (action.name == "clear") {
                now.clear();
                steps.push_back({action.start, action.end, now, true});
            }
        }

        std::size_t longest = 1;
        for (const Row& row : rows_) longest = std::max(longest, code_points(row.text).size() + (row.command ? code_points(prompt_).size() + 1 : 0));
        const double width = props["width"].get<double>();
        font_ = std::min(font_, (width - 2.0 * frame_.pad) / static_cast<double>(longest) / kAdvance);
        frame_.font = font_;
        frame_.header = font_ * 1.5;
        const double line_height = font_ * 1.4;
        frame_.box = {{}, {width, props.contains("height") ? props["height"].get<double>() : 9.0 * line_height + frame_.header + frame_.pad * 1.2}};
        const Box body = frame_.body();
        const auto fitting = std::max(1, static_cast<int>(body.size.y / line_height + 0.05));
        for (const Step& step : steps) {
            const auto count = static_cast<int>(step.rows.size()) + (step.waiting ? 1 : 0);
            const double first = std::max(0, count - fitting);
            Glide::Layout layout;
            const auto place = [&](const std::string& key, std::size_t i) { layout.emplace(key, Box::of(body.left(), body.top() + (static_cast<double>(i) - first) * line_height, body.size.x, line_height)); };
            for (std::size_t i = 0; i < step.rows.size(); ++i) place(std::to_string(step.rows[i]), i);
            if (step.waiting) place("prompt", step.rows.size());
            places_.add(step.start, step.end, std::move(layout));
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        frame_.draw(s, title_, blend(s.theme.background, Color{0xFF000000u}, 0.25));
        const Box body = frame_.body();
        const double outer = s.alpha;
        const double prompt_width = static_cast<double>(code_points(prompt_).size()) * font_ * kAdvance;
        const auto cursor = [&](double x, double y) { s.rect(Box::of(x, y - font_ * 0.5, font_ * 0.5, font_), 0.0, faded(s.theme.text, 0.75)); };
        const auto prompt = [&](const Box& box) { s.text(prompt_, {box.left(), box.center.y}, kMono, font_, s.theme.ok, Sketch::Align::left); };
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            const Row& row = rows_[i];
            const Box box = places_.at(std::to_string(i), time);
            s.part(numbered("line_", i + 1), box);
            s.alpha = outer * places_.shown(std::to_string(i), time) * seen(box, body);
            if (s.alpha <= 0.0) continue;
            if (!row.command) {
                s.text(row.text, {box.left(), box.center.y}, kMono, font_, blend(s.theme.muted, s.theme.text, 0.55), Sketch::Align::left);
                continue;
            }
            prompt(box);
            const std::size_t length = code_points(row.text).size();
            const auto typed = static_cast<std::size_t>(linear(time, row.when->start, row.when->end) * static_cast<double>(length) + 1.0e-9);
            const double x = box.left() + prompt_width;
            s.text(first_characters(row.text, typed), {x, box.center.y}, kMono, font_, s.theme.text, Sketch::Align::left);
            // The cursor stays on the command until its output moves on.
            if (i + 1 == rows_.size() || !(rows_[i + 1].when && time >= rows_[i + 1].when->start)) cursor(x + static_cast<double>(typed) * font_ * kAdvance, box.center.y);
        }
        const Box waiting = places_.at("prompt", time);
        s.alpha = outer * places_.shown("prompt", time) * seen(waiting, body);
        if (s.alpha > 0.0) {
            prompt(waiting);
            cursor(waiting.left() + prompt_width, waiting.center.y);
        }
        s.alpha = outer;
    }

private:
    static constexpr double kAdvance = 0.6;
    struct Row {
        std::string text;
        bool command = false;
        std::optional<Turnaround> when;
    };
    std::string title_;
    std::string prompt_;
    double font_ = 0.0;
    WindowFrame frame_;
    std::vector<Row> rows_;
    Glide places_;
};

}  // namespace

ComponentType code_window_type() {
    ComponentType out;
    out.id = "code.window";
    out.description = "Source code in a window, with coloured syntax and line numbers. Lines are numbered from 1. Text shrinks if the longest line would not fit.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["source"],
      "properties": {
        "language": { "type": "string", "enum": ["cpp", "c", "python", "json", "bash", "sql", "text"], "default": "cpp" },
        "source": { "type": "string", "minLength": 1, "maxLength": 20000 },
        "title": { "type": "string", "maxLength": 120, "default": "" },
        "width": { "type": "number", "minimum": 200, "maximum": 4000, "default": 1200 },
        "height": { "type": "number", "minimum": 100, "maximum": 4000, "description": "Without it, the window is as high as its code. With it, code that does not fit can be reached with scroll_to." },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 44 },
        "line_numbers": { "type": "boolean", "default": true }
      } })json");
    out.example = {{"language", "cpp"}, {"height", 340}, {"title", "main.cpp"}, {"source", "#include <iostream>\n\nint main() {\n    int* p = new int(42);  // on the heap\n    std::cout << *p << \"\\n\";\n    delete p;\n}"}};
    out.parts = {"title", "line_<number>"};
    const Json range = Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["from"],
      "properties": { "from": { "type": "integer", "minimum": 1, "maximum": 2000 }, "to": { "type": "integer", "minimum": 1, "maximum": 2000, "description": "The same as from, if left out." } } })json");
    Json replace = range;
    replace["required"].push_back("source");
    replace["properties"]["source"] = {{"type", "string"}, {"maxLength", 20000}};
    out.actions = {{"reveal_lines", "Fades lines in one after another. They are hidden before.", range, {{"from", 1}, {"to", 3}}, {"line_revealed"}},
                   {"type_lines", "Types lines character by character. They are hidden before.", range, {{"from", 4}, {"to", 7}}},
                   {"highlight_lines", "Marks lines and dims the others, until the next highlight_lines or clear_highlight.", range, {{"from", 4}}},
                   {"clear_highlight", "Ends the highlight.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()},
                   {"scroll_to", "Moves a line to the top, as far as the code goes. Needs a height.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["line"], "properties": { "line": { "type": "integer", "minimum": 1, "maximum": 2000 } } })json"), {{"line", 4}}},
                   {"replace_lines", "Puts other code in place of some lines. Lines below move, and are numbered anew.", replace, {{"from", 4}, {"to", 6}, {"source", "    auto p = std::make_unique<int>(42);\n    std::cout << *p << \"\\n\";"}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<CodeWindow>(plan); };
    return out;
}

ComponentType code_terminal_type() {
    ComponentType out;
    out.id = "code.terminal";
    out.description = "A terminal in which commands are typed and answered. It scrolls when it is full.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false,
      "properties": {
        "title": { "type": "string", "maxLength": 120, "default": "Terminal" },
        "prompt": { "type": "string", "maxLength": 60, "default": "$ " },
        "lines": { "type": "array", "maxItems": 200, "items": { "type": "string", "maxLength": 400 }, "default": [], "description": "Output that is there from the start." },
        "width": { "type": "number", "minimum": 200, "maximum": 4000, "default": 1200 },
        "height": { "type": "number", "minimum": 100, "maximum": 4000, "description": "Room for nine lines, if left out." },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 40 }
      } })json");
    out.example = {{"title", "build"}, {"prompt", "$ "}};
    out.parts = {"title", "line_<number>"};
    out.actions = {{"type_command", "Types a command after the prompt.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["text"], "properties": { "text": { "type": "string", "minLength": 1, "maxLength": 400 } } })json"),
                    {{"text", "g++ -O2 main.cpp -o demo && ./demo"}}},
                   {"print_output", "Prints lines one after another, then shows a new prompt.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["lines"], "properties": { "lines": { "type": "array", "minItems": 1, "maxItems": 100, "items": { "type": "string", "maxLength": 400 } } } })json"),
                    {{"lines", {"42", "done"}}}},
                   {"clear", "Empties the terminal.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Terminal>(plan); };
    return out;
}

}  // namespace ae
