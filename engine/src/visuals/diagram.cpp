// diagram.box, diagram.connector, diagram.table and diagram.steps.
#include <algorithm>
#include <cmath>

#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kLabel = "inter_semibold";
constexpr const char* kBody = "inter_regular";
const char* const kNoParams = R"json({ "type": "object", "additionalProperties": false, "properties": {} })json";

struct Span {
    Ticks start;
    Ticks end;
};

class DiagramBox : public Component {
public:
    explicit DiagramBox(const ComponentPlan& plan) {
        const Json& props = plan.props;
        label_ = props["label"].get<std::string>();
        size_ = {props["width"].get<double>(), props["height"].get<double>()};
        font_ = props["font_size"].get<double>();
        style_ = props["style"].get<std::string>();
        const auto first = std::find_if(plan.actions.begin(), plan.actions.end(), [](const ComponentAction& a) { return a.name == "appear" || a.name == "disappear"; });
        shown_ = Level(first != plan.actions.end() && first->name == "appear" ? 0.0 : 1.0);
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "appear") shown_.to(1.0, action.start, action.end);
            if (action.name == "disappear") shown_.to(0.0, action.start, action.end);
            if (action.name == "highlight") highlights_.push_back({action.start, action.end});
            if (action.name == "pulse") pulses_.push_back({action.start, action.end});
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const Box box{{}, size_};
        s.part("", box);
        const double shown = shown_.at(time);
        if (shown <= 0.0) return;
        double strong = 0.0;
        for (const Span& each : highlights_) strong = std::max(strong, during(time, each.start, each.end));
        double scale = 0.85 + 0.15 * shown;
        for (const Span& each : pulses_)
            if (time > each.start && time < each.end) {
                const double wave = math::sin(2.0 * math::kPi * linear(time, each.start, each.end));
                scale *= 1.0 + 0.08 * wave * wave;
            }
        const Affine at = s.at;
        const double alpha = s.alpha;
        s.at = at * place({}, 0.0, {scale, scale});
        s.alpha = alpha * shown;
        const Color color = blend(s.theme.style(style_), s.theme.accent, strong);
        s.rect(box, std::min(18.0, size_.y / 4.0), blend(s.theme.panel, color, (style_ == "default" ? 0.06 : 0.16) + 0.14 * strong), color, 3.0 + 3.0 * strong);
        s.paragraph(label_, box.grown(-font_ * 0.4), kLabel, font_, style_ == "muted" ? s.theme.muted : s.theme.text);
        s.at = at;
        s.alpha = alpha;
    }

private:
    std::string label_;
    std::string style_;
    Vec2 size_;
    double font_ = 0.0;
    Level shown_;
    std::vector<Span> highlights_;
    std::vector<Span> pulses_;
};

// Where the line from the middle of `box` towards `to` leaves the box, `gap` further on.
Vec2 edge_towards(const Box& box, Vec2 to, double gap) {
    const double dx = to.x - box.center.x;
    const double dy = to.y - box.center.y;
    const double length = std::sqrt(dx * dx + dy * dy);
    if (length < 1.0e-6) return box.center;
    double part = 1.0e18;
    if (std::fabs(dx) > 1.0e-9) part = std::min(part, box.size.x / 2.0 / std::fabs(dx));
    if (std::fabs(dy) > 1.0e-9) part = std::min(part, box.size.y / 2.0 / std::fabs(dy));
    part = std::min(part + gap / length, 0.5);
    return {box.center.x + dx * part, box.center.y + dy * part};
}

class Connector : public Component {
public:
    explicit Connector(const ComponentPlan& plan) {
        const Json& props = plan.props;
        from_ = props["from"];
        to_ = props["to"];
        label_ = props["label"].get<std::string>();
        route_ = props["route"].get<std::string>();
        style_ = props["style"].get<std::string>();
        width_ = props["stroke_width"].get<double>();
        font_ = props["font_size"].get<double>();
        const auto arrow = props["arrow"].get<std::string>();
        heads_ = {arrow == "start" || arrow == "both", arrow == "end" || arrow == "both"};
        const auto first = std::find_if(plan.actions.begin(), plan.actions.end(), [](const ComponentAction& a) { return a.name == "draw" || a.name == "retract"; });
        drawn_ = Level(first != plan.actions.end() && first->name == "draw" ? 0.0 : 1.0);
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "draw") drawn_.to(1.0, action.start, action.end);
            if (action.name == "retract") drawn_.to(0.0, action.start, action.end);
            if (action.name == "highlight") highlights_.push_back({action.start, action.end});
            if (action.name == "flow") flows_.push_back({{action.start, action.end}, int_of(action.params["count"])});
        }
    }

    void draw(Ticks time, const Surroundings& surroundings, Sketch& s) const override {
        const auto end_of = [&](const Json& end) -> std::optional<Box> {
            if (end.is_array()) return Box{{end[0].get<double>(), end[1].get<double>()}, {}};
            return surroundings(end.get<std::string>());
        };
        const auto a = end_of(from_);
        const auto b = end_of(to_);
        if (!a || !b) return;
        const Route route(points(*a, *b));
        double left = 1.0e18, top = 1.0e18, right = -1.0e18, bottom = -1.0e18;
        for (const Vec2& p : route.points()) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
        s.part("", Box::of(left, top, right - left, bottom - top));
        const Vec2 middle = route.at(0.5);
        const double drawn = drawn_.at(time);
        double strong = 0.0;
        for (const Span& each : highlights_) strong = std::max(strong, during(time, each.start, each.end));
        const Color color = blend(style_ == "default" ? s.theme.muted : s.theme.style(style_), s.theme.accent, strong);
        arrow(s, route, color, width_ * (1.0 + 0.6 * strong), drawn, heads_);
        for (const auto& [when, count] : flows_) {
            if (time < when.start || time >= when.end) continue;
            // The dots leave one after another, and the last one arrives when the clip ends.
            const double travel = linear(time, when.start, when.end) * (1.0 + 0.18 * (count - 1));
            for (int i = 0; i < count; ++i) {
                const double part = travel - 0.18 * i;
                if (part <= 0.0 || part >= 1.0 || part > drawn) continue;
                const double size = width_ * 3.4;
                s.ellipse({route.at(part), {size, size}}, s.theme.accent);
            }
        }
        if (label_.empty()) return;
        const Box around{middle, {s.theme.width(label_, kLabel, font_) + font_ * 0.7, font_ * 1.4}};
        s.part("label", around);
        const double alpha = s.alpha;
        s.alpha = alpha * std::clamp((drawn - 0.5) * 4.0, 0.0, 1.0);
        s.rect(around, font_ * 0.3, s.theme.background);
        s.text(label_, middle, kLabel, font_, blend(s.theme.text, s.theme.accent, strong));
        s.alpha = alpha;
    }

private:
    std::vector<Vec2> points(const Box& a, const Box& b) const {
        const double gap = width_ * 1.6;
        const double dx = b.center.x - a.center.x;
        const double dy = b.center.y - a.center.y;
        if (route_ == "straight") return {edge_towards(a, b.center, gap), edge_towards(b, a.center, gap)};
        // Leave through the side that has more room towards the other box.
        const double room_x = std::fabs(dx) - (a.size.x + b.size.x) / 2.0;
        const double room_y = std::fabs(dy) - (a.size.y + b.size.y) / 2.0;
        const bool sideways = room_x >= room_y;
        const auto sign = [](double v) { return v < 0.0 ? -1.0 : 1.0; };
        const Vec2 start = sideways ? Vec2{a.center.x + sign(dx) * (a.size.x / 2.0 + gap), a.center.y} : Vec2{a.center.x, a.center.y + sign(dy) * (a.size.y / 2.0 + gap)};
        const Vec2 end = sideways ? Vec2{b.center.x - sign(dx) * (b.size.x / 2.0 + gap), b.center.y} : Vec2{b.center.x, b.center.y - sign(dy) * (b.size.y / 2.0 + gap)};
        const Vec2 middle = lerp(start, end, 0.5);
        const Vec2 near = sideways ? Vec2{middle.x, start.y} : Vec2{start.x, middle.y};
        const Vec2 far = sideways ? Vec2{middle.x, end.y} : Vec2{end.x, middle.y};
        return route_ == "curved" ? curve(start, near, far, end) : std::vector<Vec2>{start, near, far, end};
    }

    Json from_;
    Json to_;
    std::string label_;
    std::string route_;
    std::string style_;
    double width_ = 0.0;
    double font_ = 0.0;
    ArrowHeads heads_;
    Level drawn_;
    std::vector<Span> highlights_;
    std::vector<std::pair<Span, int>> flows_;
};

class Table : public Component {
public:
    explicit Table(const ComponentPlan& plan) {
        const Json& props = plan.props;
        for (const Json& column : props["columns"]) columns_.push_back(column.get<std::string>());
        const Json& rows = props["rows"];
        for (std::size_t r = 0; r < rows.size(); ++r) {
            if (rows[r].size() != columns_.size())
                plan.wrong(nullptr, "E_PARAMS", "Row " + std::to_string(r + 1) + " has " + std::to_string(rows[r].size()) + " cells, but the table has " + std::to_string(columns_.size()) + " columns.");
            Row row;
            for (std::size_t c = 0; c < columns_.size(); ++c) row.cells.emplace_back(c < rows[r].size() ? text_of(rows[r][c]) : "");
            rows_.push_back(std::move(row));
        }
        font_ = props["font_size"].get<double>();
        std::vector<double> widths;
        for (const std::string& column : columns_) widths.push_back(plan.theme.width(column, kLabel, font_));
        for (const Row& row : rows_)
            for (std::size_t c = 0; c < columns_.size(); ++c) widths[c] = std::max(widths[c], plan.theme.width(row.cells[c].last(), kBody, font_));

        for (const ComponentAction& action : plan.actions) {
            const int r = int_of(action.params["row"]);
            const int c = action.params.contains("column") ? int_of(action.params["column"]) : 1;
            if (r > static_cast<int>(rows_.size()) || c > static_cast<int>(columns_.size())) {
                plan.wrong(&action, "E_PARAMS", "The table has " + std::to_string(rows_.size()) + " rows and " + std::to_string(columns_.size()) + " columns, numbered from 1.");
                continue;
            }
            Row& row = rows_[static_cast<std::size_t>(r - 1)];
            const auto column = static_cast<std::size_t>(c - 1);
            if (action.name == "reveal_row" && !row.reveal) row.reveal = Span{action.start, action.end};
            if (action.name == "highlight_cell") marks_.push_back({{action.start, action.end}, static_cast<std::size_t>(r), column});
            if (action.name == "set_cell") {
                row.cells[column].to(text_of(action.params["value"]), action.start, action.end);
                widths[column] = std::max(widths[column], plan.theme.width(row.cells[column].last(), kBody, font_));
            }
        }
        // Every column gets the room its text needs, and an equal share of what is left.
        const double width = props["width"].get<double>();
        const double pad = font_ * 1.2;
        double total = 0.0;
        for (double& each : widths) total += each += pad;
        const double spare = std::max(0.0, width - total) / static_cast<double>(widths.size());
        const double squeeze = std::min(1.0, width / total);
        double x = -width / 2.0;
        for (const double each : widths) {
            edges_.push_back(x);
            x += each * squeeze + spare;
        }
        edges_.push_back(width / 2.0);
        row_height_ = font_ * 1.9;
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const double width = edges_.back() - edges_.front();
        const double height = row_height_ * static_cast<double>(rows_.size() + 1);
        const double top = -height / 2.0;
        const Box all{{}, {width, height}};
        const auto cell = [&](std::size_t row, std::size_t column) { return Box::of(edges_[column], top + row_height_ * static_cast<double>(row), edges_[column + 1] - edges_[column], row_height_); };
        const auto row_box = [&](std::size_t row) { return Box::of(edges_.front(), top + row_height_ * static_cast<double>(row), width, row_height_); };
        const double pad = font_ * 0.6;
        const double alpha = s.alpha;
        s.part("", all);
        s.rect(row_box(0), 0.0, blend(s.theme.panel, s.theme.accent, 0.18));
        s.part("header", row_box(0));
        for (std::size_t c = 0; c < columns_.size(); ++c)
            s.fitted(columns_[c], {cell(0, c).left() + pad, cell(0, c).center.y}, kLabel, font_, s.theme.text, Sketch::Align::left, cell(0, c).size.x - 2.0 * pad);
        for (std::size_t r = 0; r < rows_.size(); ++r) {
            const Row& row = rows_[r];
            const double shown = row.reveal ? eased(time, row.reveal->start, row.reveal->end) : 1.0;
            s.part(numbered("row_", r + 1), row_box(r + 1));
            for (std::size_t c = 0; c < columns_.size(); ++c) s.part(numbered("cell_", r + 1) + numbered("_", c + 1), cell(r + 1, c));
            if (shown <= 0.0) continue;
            s.alpha = alpha * shown;
            const Affine at = s.at;
            s.at = at * place({0.0, -(1.0 - shown) * row_height_ * 0.4}, 0.0);
            s.rect(row_box(r + 1), 0.0, blend(s.theme.background, s.theme.panel, r % 2 == 0 ? 0.6 : 1.0));
            for (std::size_t c = 0; c < columns_.size(); ++c) {
                const Box box = cell(r + 1, c);
                double strong = row.cells[c].fresh(time);
                for (const Mark& mark : marks_)
                    if (mark.row == r + 1 && mark.column == c) strong = std::max(strong, during(time, mark.when.start, mark.when.end));
                if (strong > 0.0) s.rect(box.grown(-2.0), font_ * 0.15, faded(s.theme.accent, 0.22 * strong), faded(s.theme.accent, strong), 3.0);
                row.cells[c].draw(s, time, {box.left() + pad, box.center.y}, kBody, font_, s.theme.text, Sketch::Align::left, box.size.x - 2.0 * pad);
            }
            s.at = at;
            s.alpha = alpha;
        }
        s.line({{all.left(), top + row_height_}, {all.right(), top + row_height_}}, s.theme.accent, 3.0);
    }

private:
    struct Row {
        std::vector<Wording> cells;
        std::optional<Span> reveal;
    };
    struct Mark {
        Span when;
        std::size_t row;
        std::size_t column;
    };
    std::vector<std::string> columns_;
    std::vector<Row> rows_;
    std::vector<Mark> marks_;
    std::vector<double> edges_;
    double font_ = 0.0;
    double row_height_ = 0.0;
};

class Steps : public Component {
public:
    explicit Steps(const ComponentPlan& plan) {
        for (const Json& item : plan.props["items"]) items_.push_back({item.get<std::string>(), {}, Level(0.0)});
        width_ = plan.props["width"].get<double>();
        font_ = plan.props["font_size"].get<double>();
        for (const ComponentAction& action : plan.actions) {
            const int step = int_of(action.params["step"]);
            if (step > static_cast<int>(items_.size())) {
                plan.wrong(&action, "E_PARAMS", "There are only " + std::to_string(items_.size()) + " steps.");
                continue;
            }
            Item& item = items_[static_cast<std::size_t>(step - 1)];
            if (action.name == "reveal_step" && !item.reveal) item.reveal = Span{action.start, action.end};
            if (action.name == "complete_step") item.done.to(1.0, action.start, action.end);
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const double row = font_ * 2.1;
        const double height = row * static_cast<double>(items_.size());
        const double left = -width_ / 2.0;
        const double circle = font_ * 1.5;
        const double alpha = s.alpha;
        s.part("", {{}, {width_, height}});
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const Item& item = items_[i];
            const Box box = Box::of(left, -height / 2.0 + row * static_cast<double>(i), width_, row);
            s.part(numbered("step_", i + 1), box);
            const double shown = item.reveal ? eased(time, item.reveal->start, item.reveal->end) : 1.0;
            if (shown <= 0.0) continue;
            s.alpha = alpha * shown;
            const double done = item.done.at(time);
            const Vec2 middle{left + circle / 2.0 + 3.0, box.center.y};
            if (i > 0) s.line({{middle.x, middle.y - row + circle / 2.0}, {middle.x, middle.y - circle / 2.0}}, s.theme.line, 4.0, 0.0, shown);
            s.ellipse({middle, {circle, circle}}, blend(blend(s.theme.panel, s.theme.accent, 0.2), s.theme.ok, done), blend(s.theme.accent, s.theme.ok, done), 3.0);
            if (done < 1.0) {
                s.alpha = alpha * shown * (1.0 - done);
                s.text(std::to_string(i + 1), middle, kLabel, font_ * 0.85, s.theme.text);
                s.alpha = alpha * shown;
            }
            const double u = circle * 0.25;
            s.line({{middle.x - u, middle.y + u * 0.1}, {middle.x - u * 0.2, middle.y + u * 0.9}, {middle.x + u * 1.1, middle.y - u * 0.8}}, s.theme.background, font_ * 0.15, 0.0, done);
            const double x = left + circle + font_ * 0.6 + (1.0 - shown) * font_;
            s.fitted(item.text, {x, box.center.y}, kBody, font_, blend(s.theme.text, s.theme.muted, 0.6 * done), Sketch::Align::left, width_ - circle - font_ * 0.6);
        }
        s.alpha = alpha;
    }

private:
    struct Item {
        std::string text;
        std::optional<Span> reveal;
        Level done;
    };
    std::vector<Item> items_;
    double width_ = 0.0;
    double font_ = 0.0;
};

template <typename Made>
std::unique_ptr<const Component> make(const ComponentPlan& plan) {
    return std::make_unique<Made>(plan);
}

}  // namespace

ComponentType diagram_box_type() {
    ComponentType out;
    out.id = "diagram.box";
    out.description = "A labelled box. Boxes can be joined with diagram.connector.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["label"],
      "properties": {
        "label": { "type": "string", "maxLength": 300 },
        "width": { "type": "number", "minimum": 20, "maximum": 4000, "default": 360 },
        "height": { "type": "number", "minimum": 20, "maximum": 4000, "default": 150 },
        "style": { "type": "string", "enum": ["default", "accent", "ok", "warn", "danger", "muted"], "default": "default" },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 38 }
      } })json");
    out.example = {{"label", "Load balancer"}, {"style", "accent"}};
    out.actions = {{"appear", "Grows and fades in. The box is hidden before its first appear.", Json::parse(kNoParams), Json::object()},
                   {"highlight", "Lights the box up during the clip.", Json::parse(kNoParams), Json::object()},
                   {"pulse", "Swells twice.", Json::parse(kNoParams), Json::object()},
                   {"disappear", "Shrinks and fades out.", Json::parse(kNoParams), Json::object()}};
    out.make = make<DiagramBox>;
    return out;
}

ComponentType diagram_connector_type() {
    ComponentType out;
    out.id = "diagram.connector";
    out.description = "A line or arrow between two objects, parts or points. It follows them as they move. Points are relative to the connector's own position.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["from", "to"],
      "properties": {
        "from": { "anyOf": [ { "type": "string", "pattern": "^[a-z][a-z0-9_]*(#[a-z][a-z0-9_]*)?$", "description": "An object, a part such as memory_diagram#block_a, or a point." },
                             { "type": "array", "minItems": 2, "maxItems": 2, "items": { "type": "number", "minimum": -1000000, "maximum": 1000000 } } ] },
        "to": { "anyOf": [ { "type": "string", "pattern": "^[a-z][a-z0-9_]*(#[a-z][a-z0-9_]*)?$", "description": "An object, a part such as memory_diagram#block_a, or a point." },
                           { "type": "array", "minItems": 2, "maxItems": 2, "items": { "type": "number", "minimum": -1000000, "maximum": 1000000 } } ] },
        "label": { "type": "string", "maxLength": 200, "default": "" },
        "route": { "type": "string", "enum": ["straight", "curved", "elbow"], "default": "straight" },
        "arrow": { "type": "string", "enum": ["none", "start", "end", "both"], "default": "end" },
        "style": { "type": "string", "enum": ["default", "accent", "ok", "warn", "danger", "muted"], "default": "default" },
        "stroke_width": { "type": "number", "minimum": 1, "maximum": 60, "default": 6 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 30 }
      } })json");
    out.example = {{"from", {-300, 0}}, {"to", {300, 120}}, {"label", "request"}, {"route", "curved"}};
    out.parts = {"label"};
    out.refs = {"from", "to"};
    out.actions = {{"draw", "Draws the line from its start to its end. It is hidden before its first draw.", Json::parse(kNoParams), Json::object()},
                   {"flow", "Sends dots along the line.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": { "count": { "type": "integer", "minimum": 1, "maximum": 20, "default": 3 } } })json"), {{"count", 4}}},
                   {"highlight", "Lights the line up during the clip.", Json::parse(kNoParams), Json::object()},
                   {"retract", "Takes the line back to its start.", Json::parse(kNoParams), Json::object()}};
    out.make = make<Connector>;
    return out;
}

ComponentType diagram_table_type() {
    ComponentType out;
    out.id = "diagram.table";
    out.description = "A table with a header. Rows and columns are numbered from 1, without the header.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["columns", "rows"],
      "properties": {
        "columns": { "type": "array", "minItems": 1, "maxItems": 12, "items": { "type": "string", "maxLength": 100 } },
        "rows": { "type": "array", "minItems": 1, "maxItems": 40, "items": { "type": "array", "maxItems": 12, "items": { "anyOf": [ { "type": "string", "maxLength": 200 }, { "type": "number" } ] } } },
        "width": { "type": "number", "minimum": 100, "maximum": 4000, "default": 1200 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 38 }
      } })json");
    out.example = {{"columns", {"Operation", "Array", "Linked list"}}, {"rows", {{"Read by index", "O(1)", "O(n)"}, {"Insert in front", "O(n)", "?"}, {"Search", "O(n)", "O(n)"}}}};
    out.parts = {"header", "row_<number>", "cell_<row>_<column>"};
    const Json row = Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["row"], "properties": { "row": { "type": "integer", "minimum": 1, "maximum": 40 } } })json");
    Json cell = row;
    cell["required"].push_back("column");
    cell["properties"]["column"] = Json::parse(R"json({ "type": "integer", "minimum": 1, "maximum": 12 })json");
    Json set = cell;
    set["required"].push_back("value");
    set["properties"]["value"] = Json::parse(R"json({ "anyOf": [ { "type": "string", "maxLength": 200 }, { "type": "number" } ] })json");
    out.actions = {{"reveal_row", "Brings a row in. It is hidden before.", row, {{"row", 3}}},
                   {"highlight_cell", "Marks a cell during the clip.", cell, {{"row", 1}, {"column", 2}}},
                   {"set_cell", "Changes the text of a cell.", set, {{"row", 2}, {"column", 3}, {"value", "O(1)"}}}};
    out.make = make<Table>;
    return out;
}

ComponentType diagram_steps_type() {
    ComponentType out;
    out.id = "diagram.steps";
    out.description = "A numbered list of steps that can be ticked off. Steps are numbered from 1.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["items"],
      "properties": {
        "items": { "type": "array", "minItems": 1, "maxItems": 12, "items": { "type": "string", "minLength": 1, "maxLength": 200 } },
        "width": { "type": "number", "minimum": 100, "maximum": 4000, "default": 1000 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 44 }
      } })json");
    out.example = {{"items", {"Preprocess", "Compile", "Assemble", "Link"}}};
    out.parts = {"step_<number>"};
    const Json step = Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["step"], "properties": { "step": { "type": "integer", "minimum": 1, "maximum": 12 } } })json");
    out.actions = {{"reveal_step", "Brings a step in. It is hidden before.", step, {{"step", 4}}}, {"complete_step", "Ticks a step off.", step, {{"step", 1}}}};
    out.make = make<Steps>;
    return out;
}

}  // namespace ae
