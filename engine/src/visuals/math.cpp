// diagram.math: a small part of LaTeX, laid out with our own rules.
#include <algorithm>
#include <cmath>

#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kFont = "math_regular";
// All in units of the font size.
constexpr double kAxis = 0.26;      // Height of the middle of "+" and of fraction bars above the baseline.
constexpr double kAscent = 0.76;    // Of the font, with the descent below. The renderer centres a line between them.
constexpr double kDescent = 0.24;
constexpr double kBar = 0.055;

struct Source {
    std::size_t from = 0;
    std::size_t to = 0;
};

struct Glyphs {
    Vec2 at;  // Left end of the baseline.
    std::string text;
    double size = 1.0;
    Source source;
};
struct Stroke {
    std::vector<Vec2> points;
    double width = 0.0;
    Source source;
};

// Something already laid out, with its own origin at the left end of the baseline. y goes down.
struct Piece {
    std::vector<Glyphs> glyphs;
    std::vector<Stroke> strokes;
    double width = 0.0;
    double up = 0.0;
    double down = 0.0;
    enum class Class { ordinary, binary, relation, opening, closing, punctuation, large } kind = Class::ordinary;
    bool limits = false;  // Scripts go above and below, as with a sum.

    void put(const Piece& other, double x, double y) {
        for (Glyphs each : other.glyphs) {
            each.at = {each.at.x + x, each.at.y + y};
            glyphs.push_back(std::move(each));
        }
        for (Stroke each : other.strokes) {
            for (Vec2& point : each.points) point = {point.x + x, point.y + y};
            strokes.push_back(std::move(each));
        }
        up = std::max(up, other.up - y);
        down = std::max(down, other.down + y);
        width = std::max(width, x + other.width);
    }
};

std::string utf8(std::uint32_t c) {
    std::string out;
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) (out += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 0x3F));
    else if (c < 0x10000) ((out += static_cast<char>(0xE0 | c >> 12)) += static_cast<char>(0x80 | (c >> 6 & 0x3F))) += static_cast<char>(0x80 | (c & 0x3F));
    else (((out += static_cast<char>(0xF0 | c >> 18)) += static_cast<char>(0x80 | (c >> 12 & 0x3F))) += static_cast<char>(0x80 | (c >> 6 & 0x3F))) += static_cast<char>(0x80 | (c & 0x3F));
    return out;
}

using Class = Piece::Class;
struct Symbol {
    std::uint32_t code;
    Class kind;
};
const std::map<std::string, Symbol, std::less<>>& symbols() {
    static const std::map<std::string, Symbol, std::less<>> all = [] {
        std::map<std::string, Symbol, std::less<>> out = {
            {"times", {0xD7, Class::binary}},      {"cdot", {0x22C5, Class::binary}},    {"div", {0xF7, Class::binary}},        {"pm", {0xB1, Class::binary}},
            {"leq", {0x2264, Class::relation}},    {"le", {0x2264, Class::relation}},    {"geq", {0x2265, Class::relation}},    {"ge", {0x2265, Class::relation}},
            {"neq", {0x2260, Class::relation}},    {"ne", {0x2260, Class::relation}},    {"approx", {0x2248, Class::relation}}, {"equiv", {0x2261, Class::relation}},
            {"to", {0x2192, Class::relation}},     {"rightarrow", {0x2192, Class::relation}}, {"in", {0x2208, Class::relation}}, {"infty", {0x221E, Class::ordinary}},
            {"partial", {0x1D715, Class::ordinary}}, {"nabla", {0x2207, Class::ordinary}}, {"ldots", {0x2026, Class::ordinary}}, {"cdots", {0x22EF, Class::ordinary}},
            {"lfloor", {0x230A, Class::opening}},  {"rfloor", {0x230B, Class::closing}}, {"lceil", {0x2308, Class::opening}},   {"rceil", {0x2309, Class::closing}},
            {"Gamma", {0x393, Class::ordinary}},   {"Delta", {0x394, Class::ordinary}},  {"Theta", {0x398, Class::ordinary}},   {"Lambda", {0x39B, Class::ordinary}},
            {"Xi", {0x39E, Class::ordinary}},      {"Pi", {0x3A0, Class::ordinary}},     {"Sigma", {0x3A3, Class::ordinary}},   {"Phi", {0x3A6, Class::ordinary}},
            {"Psi", {0x3A8, Class::ordinary}},     {"Omega", {0x3A9, Class::ordinary}},  {"epsilon", {0x1D716, Class::ordinary}}, {"phi", {0x1D719, Class::ordinary}}};
        const char* greek[] = {"alpha", "beta", "gamma", "delta", "varepsilon", "zeta", "eta", "theta", "iota", "kappa", "lambda", "mu", "nu",
                               "xi", "omicron", "pi", "rho", "varsigma", "sigma", "tau", "upsilon", "varphi", "chi", "psi", "omega"};
        std::uint32_t code = 0x1D6FC;  // The slanted alphabet of mathematics.
        for (const char* name : greek) out.emplace(name, Symbol{code++, Class::ordinary});
        return out;
    }();
    return all;
}
const std::vector<std::string>& functions() {
    static const std::vector<std::string> all = {"log", "ln", "exp", "sin", "cos", "tan", "max", "min", "lim", "mod"};
    return all;
}

struct Unsupported {
    std::string message;
    std::vector<std::string> known;
    std::string wanted;
};

class Reader {
public:
    Reader(const std::string& text, const Theme& theme) : text_(text), theme_(theme) {}

    Piece read() {
        Piece out = row(1.0, 0, false);
        if (at_ < text_.size()) throw Unsupported{"There is a } without its {.", {}, ""};
        return out;
    }

private:
    static constexpr int kMaxDepth = 12;

    void skip_spaces() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\n' || text_[at_] == '\t')) ++at_;
    }
    std::string word() {
        std::size_t end = at_;
        while (end < text_.size() && ((text_[end] >= 'a' && text_[end] <= 'z') || (text_[end] >= 'A' && text_[end] <= 'Z'))) ++end;
        std::string out = text_.substr(at_, end - at_);
        at_ = end;
        return out;
    }

    Piece glyph(const std::string& text, double size, Class kind, std::size_t from) const {
        Piece out;
        out.width = theme_.width(text, kFont, size);
        out.glyphs.push_back({{}, text, size, {from, at_}});
        const bool low = text.size() == 1 && std::string_view("gjpqy,;Q").find(text[0]) != std::string_view::npos;
        const bool tall = kind == Class::opening || kind == Class::closing;
        out.up = size * 0.7;
        out.down = size * (low || tall ? 0.2 : 0.03);
        out.kind = kind;
        return out;
    }

    // A bracket as high as what it holds.
    Piece bracket(char c, double up, double down, double size, Class kind, std::size_t from) const {
        const double height = std::max(size * 0.95, 2.0 * std::max(up - kAxis * size, down + kAxis * size) * 1.05);
        const double scale = height / 0.95;
        Piece out;
        const std::string text(1, c);
        // Tall brackets get no thicker than half of their growth would make them.
        out.width = theme_.width(text, kFont, scale);
        out.glyphs.push_back({{0.0, -kAxis * size + kAxis * scale}, text, scale, {from, from + 1}});
        out.up = kAxis * size + height / 2.0;
        out.down = height / 2.0 - kAxis * size;
        out.kind = kind;
        return out;
    }

    // Reads until the end, a "}" or, inside \left ... \right, the closing word.
    Piece row(double size, int depth, bool in_fence) {
        if (depth > kMaxDepth) throw Unsupported{"The formula is nested more than 12 deep.", {}, ""};
        std::vector<Piece> pieces;
        for (;;) {
            skip_spaces();
            if (at_ >= text_.size() || text_[at_] == '}') break;
            if (in_fence && text_.compare(at_, 6, "\\right") == 0 && text_.compare(at_, 11, "\\rightarrow") != 0) break;
            Piece next = atom(size, depth);
            pieces.push_back(scripts(std::move(next), size, depth));
        }
        Piece out;
        double x = 0.0;
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const Class before = i > 0 ? pieces[i - 1].kind : Class::opening;
            const Class now = pieces[i].kind;
            const bool small = size < 0.8;
            // A "-" at the start or after another sign belongs to its number.
            if (now == Class::binary && (before == Class::binary || before == Class::relation || before == Class::opening)) pieces[i].kind = Class::ordinary;
            else if (i > 0 && !small && (now == Class::relation || before == Class::relation)) x += 0.28 * size;
            else if (i > 0 && !small && (now == Class::binary || before == Class::binary)) x += 0.22 * size;
            else if (i > 0 && (before == Class::punctuation || before == Class::large || (now == Class::large && before != Class::opening))) x += 0.17 * size;
            out.put(pieces[i], x, 0.0);
            x += pieces[i].width;
        }
        out.width = x;
        if (pieces.empty()) out.up = 0.7 * size;
        return out;
    }

    Piece group(double size, int depth) {
        skip_spaces();
        if (at_ >= text_.size()) throw Unsupported{"The formula ends where something in { } is needed.", {}, ""};
        if (text_[at_] != '{') return atom(size, depth + 1);
        ++at_;
        Piece out = row(size, depth + 1, false);
        if (at_ >= text_.size()) throw Unsupported{"There is a { without its }.", {}, ""};
        ++at_;
        return out;
    }

    Piece scripts(Piece base, double size, int depth) {
        std::optional<Piece> above;
        std::optional<Piece> below;
        const double small = std::max(size * 0.66, 0.45);
        for (;;) {
            skip_spaces();
            if (at_ >= text_.size() || (text_[at_] != '^' && text_[at_] != '_')) break;
            const bool up = text_[at_++] == '^';
            if (up ? above.has_value() : below.has_value()) throw Unsupported{"Two scripts in the same place. Group them with { }.", {}, ""};
            (up ? above : below) = group(small, depth);
        }
        if (!above && !below) return base;
        Piece out;
        out.kind = base.kind;
        if (base.limits) {
            const double width = std::max({base.width, above ? above->width : 0.0, below ? below->width : 0.0});
            out.put(base, (width - base.width) / 2.0, 0.0);
            if (above) out.put(*above, (width - above->width) / 2.0, -(base.up + above->down + 0.12 * size));
            if (below) out.put(*below, (width - below->width) / 2.0, base.down + below->up + 0.12 * size);
            out.width = width;
            return out;
        }
        out.put(base, 0.0, 0.0);
        const double x = base.width + 0.05 * size;
        if (above) out.put(*above, x, -std::max(0.38 * size, base.up - 0.32 * size));
        if (below) out.put(*below, base.kind == Class::large ? x - 0.25 * size : x, std::max(0.2 * size, base.down + 0.08 * size));
        out.width += 0.04 * size;
        return out;
    }

    Piece atom(double size, int depth) {
        const std::size_t from = at_;
        const char c = text_[at_];
        if (c == '{') return group(size, depth);
        if (c == '\\') return command(size, depth);
        if (c == '^' || c == '_') throw Unsupported{std::string("There is nothing before the ") + c + ".", {}, ""};
        if (c >= '0' && c <= '9') {
            while (at_ < text_.size() && ((text_[at_] >= '0' && text_[at_] <= '9') || (text_[at_] == '.' && at_ + 1 < text_.size() && text_[at_ + 1] >= '0' && text_[at_ + 1] <= '9'))) ++at_;
            return glyph(text_.substr(from, at_ - from), size, Class::ordinary, from);
        }
        ++at_;
        if (c >= 'a' && c <= 'z') {
            Piece out = glyph(c == 'h' ? utf8(0x210E) : utf8(0x1D44E + static_cast<std::uint32_t>(c - 'a')), size, Class::ordinary, from);
            const bool low = std::string_view("fgjpqy").find(c) != std::string_view::npos;
            const bool high = std::string_view("bdfhijklt").find(c) != std::string_view::npos;
            out.up = size * (high ? 0.7 : 0.48);
            out.down = size * (low ? 0.22 : 0.02);
            return out;
        }
        if (c >= 'A' && c <= 'Z') return glyph(utf8(0x1D434 + static_cast<std::uint32_t>(c - 'A')), size, Class::ordinary, from);
        switch (c) {
            case '+': return glyph("+", size, Class::binary, from);
            case '-': return glyph(utf8(0x2212), size, Class::binary, from);
            case '*': return glyph(utf8(0x2217), size, Class::binary, from);
            case '/': return glyph("/", size, Class::ordinary, from);
            case '=': case '<': case '>': case ':': return glyph(std::string(1, c), size, Class::relation, from);
            case '(': case '[': return glyph(std::string(1, c), size, Class::opening, from);
            case ')': case ']': return glyph(std::string(1, c), size, Class::closing, from);
            case ',': case ';': return glyph(std::string(1, c), size, Class::punctuation, from);
            case '|': case '!': case '.': case '\'': case '?': return glyph(c == '\'' ? utf8(0x2032) : std::string(1, c), size, Class::ordinary, from);
            default: break;
        }
        std::size_t end = at_;
        while (end < text_.size() && (static_cast<unsigned char>(text_[end]) & 0xC0u) == 0x80u) ++end;
        throw Unsupported{"\"" + text_.substr(from, end - from) + "\" cannot be used in a formula.", {}, ""};
    }

    Piece command(double size, int depth) {
        const std::size_t from = at_++;
        const std::string name = word();
        if (name.empty()) {
            const char c = at_ < text_.size() ? text_[at_] : ' ';
            if (c == '{' || c == '}' || c == '%' || c == '_' || c == '#' || c == '&') {
                ++at_;
                return glyph(std::string(1, c), size, c == '{' ? Class::opening : c == '}' ? Class::closing : Class::ordinary, from);
            }
            if (c == ',' || c == ' ' || c == ';' || c == ':') {
                if (at_ < text_.size()) ++at_;
                Piece space;
                space.width = size * (c == ';' ? 0.28 : 0.17);
                return space;
            }
            throw Unsupported{"A \\ must be followed by the name of a command.", {}, ""};
        }
        if (const auto symbol = symbols().find(name); symbol != symbols().end()) {
            Piece out = glyph(utf8(symbol->second.code), size, symbol->second.kind, from);
            if (std::string_view(" beta gamma zeta eta mu xi rho varsigma varphi phi chi psi ").find(" " + name + " ") != std::string_view::npos) out.down = 0.22 * size;
            return out;
        }
        if (std::find(functions().begin(), functions().end(), name) != functions().end()) {
            Piece out = glyph(name, size, Class::large, from);
            out.limits = name == "lim" || name == "max" || name == "min";
            return out;
        }
        if (name == "frac") {
            const double inner = std::max(size * (depth == 0 ? 0.9 : 0.75), 0.45);
            const Piece top = group(inner, depth);
            const Piece bottom = group(inner, depth);
            const double width = std::max(top.width, bottom.width) + 0.24 * size;
            Piece out;
            const double gap = 0.14 * size;
            out.put(top, (width - top.width) / 2.0, -(kAxis * size + gap + top.down));
            out.put(bottom, (width - bottom.width) / 2.0, -kAxis * size + gap + bottom.up);
            out.strokes.push_back({{{0.04 * size, -kAxis * size}, {width - 0.04 * size, -kAxis * size}}, kBar * size, {from, at_}});
            out.width = width;
            return out;
        }
        if (name == "sqrt") {
            const Piece inner = group(size, depth);
            Piece out;
            const double sign = 0.62 * size;
            out.put(inner, sign, 0.0);
            const double top = -(std::max(inner.up, 0.6 * size) + 0.14 * size);
            const double bottom = std::max(inner.down, 0.02 * size) + 0.04 * size;
            out.strokes.push_back({{{0.06 * size, lerp(top, bottom, 0.58)}, {0.18 * size, lerp(top, bottom, 0.5)}, {0.34 * size, bottom}, {0.54 * size, top}, {sign + inner.width + 0.06 * size, top}}, kBar * size, {from, at_}});
            out.up = -top + 0.05 * size;
            out.down = std::max(out.down, bottom);
            out.width = sign + inner.width + 0.12 * size;
            return out;
        }
        if (name == "sum" || name == "prod" || name == "int") {
            const double scale = size * (name == "int" ? 1.7 : 1.45);
            Piece out;
            const std::string text = utf8(name == "sum" ? 0x2211 : name == "prod" ? 0x220F : 0x222B);
            out.width = theme_.width(text, kFont, scale);
            out.glyphs.push_back({{0.0, -kAxis * size + kAxis * scale}, text, scale, {from, at_}});
            out.up = kAxis * size + 0.52 * scale;
            out.down = 0.52 * scale - kAxis * size;
            out.kind = Class::large;
            out.limits = name != "int";
            return out;
        }
        if (name == "text") {
            skip_spaces();
            const std::size_t end = text_.find('}', at_);
            if (at_ >= text_.size() || text_[at_] != '{' || end == std::string::npos) throw Unsupported{"\\text needs words in { }.", {}, ""};
            const std::string words = text_.substr(at_ + 1, end - at_ - 1);
            at_ = end + 1;
            Piece out = glyph(words, size, Class::ordinary, from);
            out.down = 0.2 * size;
            return out;
        }
        if (name == "left") {
            skip_spaces();
            const auto delimiter = [&](std::string_view allowed) {
                skip_spaces();
                if (at_ >= text_.size() || allowed.find(text_[at_]) == std::string_view::npos) throw Unsupported{"\\left and \\right need one of ( ) [ ] | .", {}, ""};
                return text_[at_++];
            };
            const std::size_t open_at = at_;
            const char open = delimiter("([|.");
            const Piece inner = row(size, depth + 1, true);
            if (text_.compare(at_, 6, "\\right") != 0) throw Unsupported{"There is a \\left without its \\right.", {}, ""};
            at_ += 6;
            const std::size_t close_at = at_;
            const char close = delimiter(")]|.");
            Piece out;
            double x = 0.0;
            if (open != '.') {
                const Piece piece = bracket(open, inner.up, inner.down, size, Class::opening, open_at);
                out.put(piece, 0.0, 0.0);
                x = piece.width;
            }
            out.put(inner, x, 0.0);
            x += inner.width;
            if (close != '.') {
                const Piece piece = bracket(close, inner.up, inner.down, size, Class::closing, close_at);
                out.put(piece, x, 0.0);
                x += piece.width;
            }
            out.width = x;
            return out;
        }
        if (name == "quad") {
            Piece space;
            space.width = size;
            return space;
        }
        std::vector<std::string> known = {"frac", "sqrt", "sum", "prod", "int", "text", "left", "right", "quad"};
        for (const auto& [each, unused] : symbols()) known.push_back(each);
        known.insert(known.end(), functions().begin(), functions().end());
        throw Unsupported{"\\" + name + " is not supported.", std::move(known), name};
    }

    const std::string& text_;
    const Theme& theme_;
    std::size_t at_ = 0;
};

class Formula : public Component {
public:
    explicit Formula(const ComponentPlan& plan) {
        const auto latex = plan.props["latex"].get<std::string>();
        try {
            piece_ = Reader(latex, plan.theme).read();
        } catch (const Unsupported& problem) {
            plan.report({nullptr, "E_MATH_UNSUPPORTED", problem.message, problem.wanted, problem.known});
            return;
        }
        font_ = plan.props["font_size"].get<double>();
        if (plan.props.contains("width") && piece_.width > 0.0) font_ = std::min(font_, plan.props["width"].get<double>() / piece_.width);
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "reveal" && !reveal_) reveal_ = Turnaround{action.start, action.end};
            if (action.name != "highlight_term") continue;
            const auto term = action.params["term"].get<std::string>();
            std::size_t found = latex.find(term);
            for (int left = int_of(action.params["occurrence"]) - 1; left > 0 && found != std::string::npos; --left) found = latex.find(term, found + 1);
            if (found == std::string::npos) plan.wrong(&action, "E_PARAMS", "The formula does not contain \"" + term + "\" that many times. Write it exactly as in \"latex\".");
            else marks_.push_back({{action.start, action.end}, {found, found + term.size()}});
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const Affine outer = s.at;
        const double alpha = s.alpha;
        s.part("", {{}, {piece_.width * font_, (piece_.up + piece_.down) * font_}});
        // From the formula's own units, with the baseline at 0, to the middle of the component.
        const Vec2 shift{-piece_.width / 2.0 * font_, (piece_.up - piece_.down) / 2.0 * font_};
        const auto place_of = [&](Vec2 p) { return Vec2{p.x * font_ + shift.x, p.y * font_ + shift.y}; };
        // It is written from left to right.
        const auto shown = [&](double x) {
            if (!reveal_) return 1.0;
            const double part = piece_.width > 0.0 ? x / piece_.width : 0.0;
            return std::clamp(linear(time, reveal_->start, reveal_->end) * 1.25 - part, 0.0, 0.25) * 4.0;
        };
        const auto lit = [&](const Source& source) {
            double out = 0.0;
            for (const auto& [when, term] : marks_)
                if (source.from >= term.from && source.to <= term.to) out = std::max(out, during(time, when.start, when.end));
            return out;
        };
        for (const Glyphs& each : piece_.glyphs) {
            s.alpha = alpha * shown(each.at.x);
            const double strong = lit(each.source);
            const Vec2 at = place_of({each.at.x, each.at.y - (kAscent - kDescent) / 2.0 * each.size});
            s.text(each.text, at, kFont, each.size * font_, blend(s.theme.text, s.theme.accent, strong), Sketch::Align::left);
        }
        for (const Stroke& each : piece_.strokes) {
            s.alpha = alpha * shown(each.points.front().x);
            std::vector<Vec2> points;
            for (const Vec2& point : each.points) points.push_back(place_of(point));
            s.line(std::move(points), blend(s.theme.text, s.theme.accent, lit(each.source)), each.width * font_);
        }
        s.alpha = alpha;
        s.at = outer;
    }

private:
    Piece piece_;
    double font_ = 0.0;
    std::optional<Turnaround> reveal_;
    std::vector<std::pair<Turnaround, Source>> marks_;
};

}  // namespace

ComponentType diagram_math_type() {
    ComponentType out;
    out.id = "diagram.math";
    out.description = "A formula in a small part of LaTeX: numbers, letters, operators, Greek letters, \\frac, \\sqrt, \\sum, \\prod, \\int, \\log and similar functions, scripts, \\left( \\right) and \\text.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["latex"],
      "properties": {
        "latex": { "type": "string", "minLength": 1, "maxLength": 1000 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 400, "default": 96 },
        "width": { "type": "number", "minimum": 50, "maximum": 4000, "description": "The formula shrinks if it is wider than this." }
      } })json");
    out.example = {{"latex", "\\text{softmax}(z)_i = \\frac{e^{z_i}}{\\sum_{j=1}^{n} e^{z_j}}"}};
    out.actions = {{"reveal", "Writes the formula from left to right. It is hidden before.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()},
                   {"highlight_term", "Colours a part of the formula during the clip.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["term"], "properties": {
                      "term": { "type": "string", "minLength": 1, "maxLength": 1000, "description": "A piece of \"latex\", written exactly as there." }, "occurrence": { "type": "integer", "minimum": 1, "maximum": 100, "default": 1 } } })json"),
                    {{"term", "\\sum_{j=1}^{n} e^{z_j}"}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Formula>(plan); };
    return out;
}

}  // namespace ae
