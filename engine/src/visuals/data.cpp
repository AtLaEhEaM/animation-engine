// data.array and memory.blocks.
#include <algorithm>
#include <cmath>

#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kValue = "mono_bold";
constexpr const char* kSmall = "mono_regular";
constexpr const char* kLabel = "inter_semibold";

struct Span {
    Ticks start;
    Ticks end;
};

class Array : public Component {
public:
    explicit Array(const ComponentPlan& plan) {
        const Json& props = plan.props;
        cell_ = props["cell_size"].get<double>();
        font_ = props["font_size"].get<double>();
        numbers_ = props["show_index"].get<bool>();
        std::vector<std::size_t> now;
        for (const Json& value : props["values"]) {
            now.push_back(cells_.size());
            cells_.push_back({Wording(text_of(value)), {}, {}, {}});
        }
        if (props.contains("labels")) {
            for (const Json& label : props["labels"]) labels_.push_back(label.get<std::string>());
            if (labels_.size() != now.size()) plan.wrong(nullptr, "E_PARAMS", "There are " + std::to_string(now.size()) + " values, but " + std::to_string(labels_.size()) + " labels.");
        }
        most_ = now.size();
        const auto arrange = [&](Ticks start, Ticks end) {
            Glide::Layout layout;
            for (std::size_t i = 0; i < now.size(); ++i) layout.emplace(std::to_string(now[i]), Box{{(static_cast<double>(i) - (static_cast<double>(now.size()) - 1.0) / 2.0) * cell_, 0.0}, {cell_, cell_}});
            places_.add(start, end, std::move(layout));
            counts_.push_back({start, end, now.size()});
            most_ = std::max(most_, now.size());
        };
        arrange(0, 0);
        for (const ComponentAction& action : plan.actions) {
            const auto cell = [&](const char* name, std::size_t extra = 0) -> std::optional<std::size_t> {
                const auto index = static_cast<std::size_t>(int_of(action.params[name]));
                if (index < now.size() + extra) return index;
                plan.wrong(&action, "E_COMPONENT_STATE", now.empty() ? "The array is empty at this time." : "The array has the indices 0 to " + std::to_string(now.size() - 1) + " at this time. There is no index " + std::to_string(index) + ".");
                return std::nullopt;
            };
            const Span when{action.start, action.end};
            if (action.name == "compare" || action.name == "swap") {
                const auto a = cell("a");
                const auto b = cell("b");
                if (!a || !b) continue;
                if (*a == *b) {
                    plan.wrong(&action, "E_PARAMS", "\"a\" and \"b\" must be different.");
                    continue;
                }
                for (const std::size_t each : {now[*a], now[*b]}) (action.name == "swap" ? cells_[each].marks : cells_[each].compares).push_back(when);
                if (action.name == "swap") {
                    cells_[now[*a]].hops.emplace_back(when, -1.0);
                    cells_[now[*b]].hops.emplace_back(when, 1.0);
                    std::swap(now[*a], now[*b]);
                    arrange(action.start, action.end);
                }
            } else if (action.name == "set_value") {
                if (const auto at = cell("index")) {
                    cells_[now[*at]].value.to(text_of(action.params["value"]), action.start, action.end);
                    cells_[now[*at]].marks.push_back(when);
                }
            } else if (action.name == "highlight") {
                const auto from = cell("from");
                const auto to = action.params.contains("to") ? cell("to") : from;
                if (from && to)
                    for (std::size_t i = std::min(*from, *to); i <= std::max(*from, *to); ++i) cells_[now[i]].marks.push_back(when);
            } else if (action.name == "insert") {
                if (const auto at = cell("index", 1)) {
                    now.insert(now.begin() + static_cast<std::ptrdiff_t>(*at), cells_.size());
                    cells_.push_back({Wording(text_of(action.params["value"])), {when}, {}, {}});
                    arrange(action.start, action.end);
                }
            } else if (action.name == "remove") {
                if (const auto at = cell("index")) {
                    now.erase(now.begin() + static_cast<std::ptrdiff_t>(*at));
                    arrange(action.start, action.end);
                }
            }
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        double count = 0.0;
        for (const Count& each : counts_) count = each.start == 0 && each.end == 0 ? static_cast<double>(each.cells) : lerp(count, static_cast<double>(each.cells), eased(time, each.start, each.end));
        const double below = numbers_ ? font_ * 1.3 : 0.0;
        s.part("", Box::of(-count * cell_ / 2.0, -cell_ / 2.0, count * cell_, cell_ + below));
        const double alpha = s.alpha;
        const Affine outer = s.at;
        // Moving cells are drawn last, so that they pass over the others.
        for (const bool moving : {false, true})
            for (std::size_t i = 0; i < cells_.size(); ++i) {
                const Cell& cell = cells_[i];
                double hop = 0.0;
                bool hops = false;
                for (const auto& [when, side] : cell.hops)
                    if (time > when.start && time < when.end) {
                        hop += side * math::sin(math::kPi * eased(time, when.start, when.end)) * cell_ * 1.05;
                        hops = true;
                    }
                if (hops != moving) continue;
                const double shown = places_.shown(std::to_string(i), time);
                if (shown <= 0.0) continue;
                Box box = places_.at(std::to_string(i), time);
                double marked = 0.0;
                double compared = 0.0;
                for (const Span& each : cell.marks) marked = std::max(marked, during(time, each.start, each.end));
                for (const Span& each : cell.compares) compared = std::max(compared, during(time, each.start, each.end));
                box.center.y += hop - compared * cell_ * 0.14 - (1.0 - shown) * cell_ * 0.7;
                const Color edge = blend(blend(s.theme.style("default"), s.theme.warn, compared), s.theme.accent, marked);
                s.alpha = alpha * shown;
                s.rect(box.grown(-4.0), cell_ * 0.1, blend(s.theme.panel, edge, 0.08 + 0.22 * std::max(marked, compared)), edge, 3.0 + 2.0 * std::max(marked, compared));
                cell.value.draw(s, time, box.center, kValue, font_, s.theme.text, Sketch::Align::center, cell_ * 0.8);
            }
        s.alpha = alpha;
        for (std::size_t i = 0; i < most_; ++i) {
            // Slots appear and vanish at the end, while the row stays centred.
            const double there = std::clamp(count - static_cast<double>(i), 0.0, 1.0);
            const double x = (static_cast<double>(i) - (count - 1.0) / 2.0) * cell_;
            s.part(numbered("cell_", i), {{x, 0.0}, {cell_, cell_}});
            if (!numbers_) continue;
            s.alpha = alpha * there;
            s.fitted(i < labels_.size() ? labels_[i] : std::to_string(i), {x, cell_ / 2.0 + font_ * 0.75}, kSmall, font_ * 0.8, s.theme.muted, Sketch::Align::center, cell_ * 0.95);
        }
        s.alpha = alpha;
        s.at = outer;
    }

private:
    struct Cell {
        Wording value;
        std::vector<Span> marks;
        std::vector<Span> compares;
        std::vector<std::pair<Span, double>> hops;  // -1 passes above, 1 below.
    };
    struct Count {
        Ticks start;
        Ticks end;
        std::size_t cells;
    };
    double cell_ = 0.0;
    double font_ = 0.0;
    bool numbers_ = true;
    std::vector<Cell> cells_;
    std::vector<std::string> labels_;
    std::vector<Count> counts_;
    std::size_t most_ = 0;
    Glide places_;
};

class Blocks : public Component {
public:
    explicit Blocks(const ComponentPlan& plan) {
        const Json& props = plan.props;
        columns_ = static_cast<std::size_t>(int_of(props["columns"]));
        size_ = {props["cell_width"].get<double>(), props["cell_height"].get<double>()};
        font_ = props["font_size"].get<double>();
        show_addresses_ = props["show_addresses"].get<bool>();
        std::uint64_t address = 0;
        for (const char c : props["start_address"].get<std::string>().substr(2)) address = address * 16 + static_cast<std::uint64_t>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        for (const Json& value : props["cells"]) {
            const std::string text = text_of(value);
            char digits[20];
            std::size_t length = 0;
            for (std::uint64_t left = address; length == 0 || left > 0; left /= 16) digits[length++] = "0123456789ABCDEF"[left % 16];
            std::string name = "0x";
            while (length > 0) name += digits[--length];
            cells_.push_back({Wording(text), Level(text.empty() ? 0.0 : 1.0), name});
            address += static_cast<std::uint64_t>(int_of(props["cell_bytes"]));
        }
        for (const ComponentAction& action : plan.actions) {
            const auto from = static_cast<std::size_t>(int_of(action.params["from"]));
            const auto to = action.params.contains("to") ? static_cast<std::size_t>(int_of(action.params["to"])) : from;
            if (from > to || to >= cells_.size()) {
                plan.wrong(&action, "E_PARAMS", "The cells are numbered from 0 to " + std::to_string(cells_.size() - 1) + ". Cells " + std::to_string(from) + " to " + std::to_string(to) + " do not fit.");
                continue;
            }
            if (action.name == "highlight_range") {
                marks_.push_back({{action.start, action.end}, from, to, action.params["label"].get<std::string>()});
                continue;
            }
            for (std::size_t i = from; i <= to; ++i) {
                const Turnaround when = stagger(action, i - from, to - from + 1);
                const bool fill = action.name == "fill";
                if (fill) cells_[i].value.to(text_of(action.params["value"]), when.start, when.end);
                else cells_[i].value.to("", when.start, when.end);
                cells_[i].full.to(fill ? 1.0 : 0.0, when.start, when.end);
            }
        }
        labelled_ = std::any_of(marks_.begin(), marks_.end(), [](const Mark& mark) { return !mark.label.empty(); });
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const std::size_t rows = (cells_.size() + columns_ - 1) / columns_;
        const double above = labelled_ ? font_ * 1.5 : font_ * 0.2;
        const double pitch = size_.y + (show_addresses_ ? font_ * 1.4 : 0.0) + above;
        const double width = size_.x * static_cast<double>(std::min(columns_, cells_.size()));
        const double top = -pitch * static_cast<double>(rows) / 2.0;
        const auto cell = [&](std::size_t i) { return Box::of(-width / 2.0 + size_.x * static_cast<double>(i % columns_), top + above + pitch * static_cast<double>(i / columns_), size_.x, size_.y); };
        s.part("", {{}, {width, pitch * static_cast<double>(rows)}});
        const double alpha = s.alpha;
        for (std::size_t i = 0; i < cells_.size(); ++i) {
            const Box box = cell(i);
            s.part(numbered("cell_", i), box);
            const double full = cells_[i].full.at(time);
            s.rect(box, 0.0, blend(blend(s.theme.background, s.theme.panel, 0.6), s.theme.accent, 0.22 * full), s.theme.style("default"), 3.0);
            cells_[i].value.draw(s, time, box.center, kValue, font_, s.theme.text, Sketch::Align::center, size_.x * 0.85);
            if (show_addresses_) s.fitted(cells_[i].address, {box.center.x, box.bottom() + font_ * 0.6}, kSmall, font_ * 0.8, s.theme.muted, Sketch::Align::center, size_.x * 0.94);
        }
        for (const Mark& mark : marks_) {
            const double strong = during(time, mark.when.start, mark.when.end);
            if (strong <= 0.0) continue;
            s.alpha = alpha * strong;
            for (std::size_t row = mark.from / columns_; row <= mark.to / columns_; ++row) {
                const Box first = cell(std::max(mark.from, row * columns_));
                const Box last = cell(std::min(mark.to, row * columns_ + columns_ - 1));
                const Box all = Box::of(first.left(), first.top(), last.right() - first.left(), size_.y);
                s.rect(all.grown(3.0), 6.0, faded(s.theme.warn, 0.14), s.theme.warn, 6.0);
                if (row == mark.from / columns_) s.fitted(mark.label, {all.center.x, all.top() - font_ * 0.8}, kLabel, font_, s.theme.warn, Sketch::Align::center, width);
            }
        }
        s.alpha = alpha;
    }

private:
    struct Cell {
        Wording value;
        Level full;
        std::string address;
    };
    struct Mark {
        Span when;
        std::size_t from;
        std::size_t to;
        std::string label;
    };
    std::size_t columns_ = 8;
    Vec2 size_;
    double font_ = 0.0;
    bool show_addresses_ = true;
    bool labelled_ = false;
    std::vector<Cell> cells_;
    std::vector<Mark> marks_;
};

const char* const kValueSchema = R"json({ "anyOf": [ { "type": "string", "maxLength": 60 }, { "type": "number" } ] })json";

Json with_value(Json schema) {
    schema["required"].push_back("value");
    schema["properties"]["value"] = Json::parse(kValueSchema);
    return schema;
}

}  // namespace

ComponentType data_array_type() {
    ComponentType out;
    out.id = "data.array";
    out.description = "An array of cells with their indices, which start at 0. Indices in actions are those of that moment.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["values"],
      "properties": {
        "labels": { "type": "array", "maxItems": 40, "items": { "type": "string", "maxLength": 40 }, "description": "Shown under the cells instead of the indices." },
        "show_index": { "type": "boolean", "default": true },
        "cell_size": { "type": "number", "minimum": 20, "maximum": 600, "default": 140, "description": "Width and height of a cell. Cells touch, so it is also the distance between their middles. The row is centred on the object's position, with the indices below it." },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 48 }
      } })json");
    out.props["properties"]["values"] = {{"type", "array"}, {"minItems", 1}, {"maxItems", 40}, {"items", Json::parse(kValueSchema)}};
    out.example = {{"values", {7, 3, 9, 1, 5}}};
    out.parts = {"cell_<index>"};
    const Json two = Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["a", "b"], "properties": { "a": { "type": "integer", "minimum": 0, "maximum": 1000 }, "b": { "type": "integer", "minimum": 0, "maximum": 1000 } } })json");
    const Json one = Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["index"], "properties": { "index": { "type": "integer", "minimum": 0, "maximum": 1000 } } })json");
    out.actions = {{"compare", "Lifts two cells during the clip.", two, {{"a", 0}, {"b", 1}}},
                   {"swap", "Lets two cells change places.", two, {{"a", 0}, {"b", 1}}},
                   {"set_value", "Changes the value of a cell.", with_value(one), {{"index", 2}, {"value", 8}}},
                   {"highlight", "Marks a cell or a range during the clip.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["from"], "properties": { "from": { "type": "integer", "minimum": 0, "maximum": 1000 }, "to": { "type": "integer", "minimum": 0, "maximum": 1000, "description": "The same as from, if left out." } } })json"),
                    {{"from", 1}, {"to", 3}}},
                   {"insert", "Puts a new cell in. Those after it move on.", with_value(one), {{"index", 2}, {"value", 4}}},
                   {"remove", "Takes a cell out. Those after it move up.", one, {{"index", 0}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Array>(plan); };
    return out;
}

ComponentType memory_blocks_type() {
    ComponentType out;
    out.id = "memory.blocks";
    out.description = "A stretch of memory as cells with addresses. Cells are numbered from 0; an empty text is a free cell.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["cells"],
      "properties": {
        "start_address": { "type": "string", "pattern": "^0x[0-9A-Fa-f]{1,12}$", "default": "0x1000" },
        "cell_bytes": { "type": "integer", "minimum": 1, "maximum": 65536, "default": 1 },
        "columns": { "type": "integer", "minimum": 1, "maximum": 32, "default": 8 },
        "cell_width": { "type": "number", "minimum": 20, "maximum": 600, "default": 150 },
        "cell_height": { "type": "number", "minimum": 20, "maximum": 600, "default": 110 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 38 },
        "show_addresses": { "type": "boolean", "default": true }
      } })json");
    out.props["properties"]["cells"] = {{"type", "array"}, {"minItems", 1}, {"maxItems", 128}, {"items", Json::parse(kValueSchema)}};
    out.example = {{"cells", {"H", "i", "!", "\\0", "", "", "", ""}}, {"start_address", "0x7F20"}};
    out.parts = {"cell_<number>"};
    const Json range = Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["from"], "properties": { "from": { "type": "integer", "minimum": 0, "maximum": 1000 }, "to": { "type": "integer", "minimum": 0, "maximum": 1000, "description": "The same as from, if left out." } } })json");
    Json labelled = range;
    labelled["properties"]["label"] = {{"type", "string"}, {"maxLength", 60}, {"default", ""}};
    out.actions = {{"fill", "Writes a value into cells one after another.", with_value(range), {{"from", 4}, {"to", 7}, {"value", "2A"}}},
                   {"highlight_range", "Frames cells during the clip, with a label above.", labelled, {{"from", 4}, {"to", 7}, {"label", "int, 4 bytes"}}},
                   {"clear", "Empties cells.", range, {{"from", 0}, {"to", 3}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Blocks>(plan); };
    return out;
}

}  // namespace ae
