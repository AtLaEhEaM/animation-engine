// memory.stack_heap: stack frames with variables, blocks on the heap and the pointers between them.
#include <algorithm>
#include <cmath>

#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kLabel = "inter_semibold";
constexpr const char* kName = "mono_bold";
constexpr const char* kValue = "mono_regular";
constexpr const char* kUnknown = "?";
constexpr const char* kNull = "nullptr";

struct Span {
    Ticks start;
    Ticks end;
};

class StackHeap : public Component {
public:
    explicit StackHeap(const ComponentPlan& plan) : plan_(&plan) {
        const Json& props = plan.props;
        size_ = {props["width"].get<double>(), props["height"].get<double>()};
        font_ = props["font_size"].get<double>();
        addresses_ = props["show_addresses"].get<bool>();
        for (const Json& frame : props["stack_frames"]) {
            const auto id = frame["id"].get<std::string>();
            if (!is_new(nullptr, id)) continue;
            stack_.push_back(id);
            frames_.emplace(id, Frame{frame.value("label", id), {}});
            if (!frame.contains("variables")) continue;
            for (const Json& variable : frame["variables"]) add_variable(nullptr, id, variable);
        }
        for (const Json& block : props["blocks"]) allocate(nullptr, block);
        for (const Json& frame : props["stack_frames"])
            if (frame.contains("variables"))
                for (const Json& variable : frame["variables"])
                    if (variable.contains("points_to")) connect(nullptr, variable["id"].get<std::string>(), variable["points_to"].get<std::string>());
        remember(nullptr);
        for (const ComponentAction& action : plan.actions) {
            play(action);
            remember(&action);
        }
        arrange();
        plan_ = nullptr;
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        s.part("", {{}, size_});
        const double alpha = s.alpha;
        for (const auto& [panel, title] : {std::pair(stack_panel(), "Stack"), std::pair(heap_panel(), "Heap")}) {
            s.part(title[0] == 'S' ? "stack" : "heap", panel);
            s.rect(panel, 22.0, blend(s.theme.background, s.theme.panel, 0.55), s.theme.line, 3.0);
            s.text(title, {panel.left() + font_ * 0.8, panel.top() + font_ * 1.05}, kLabel, font_ * 1.15, s.theme.muted, Sketch::Align::left);
        }
        const auto strong = [&](const std::string& id) {
            double out = 0.0;
            for (const auto& [name, when] : marks_)
                if (name == id) out = std::max(out, during(time, when.start, when.end));
            return out;
        };
        const auto wrong = [&](const std::string& id) {
            double out = 0.0;
            for (const auto& [name, when] : mistakes_)
                if (name == id) out = std::max(out, during(time, when.start, when.end));
            return out;
        };
        const double stack = stack_font_;
        for (const auto& [id, frame] : frames_) {
            const Box box = places_.at(id, time);
            s.part(id, box);
            const double shown = places_.shown(id, time);
            if (shown <= 0.0) continue;
            s.alpha = alpha * shown;
            const Color edge = blend(s.theme.style("default"), s.theme.accent, strong(id));
            s.rect(box, 14.0, s.theme.panel, edge, 3.0);
            s.fitted(frame.label, {box.left() + stack * 0.6, box.top() + stack * 0.95}, kValue, stack, s.theme.accent, Sketch::Align::left, box.size.x - stack * 1.2);
        }
        for (const auto& [id, variable] : variables_) {
            const Box row = places_.at(id, time);
            const Box cell = cell_of(row);
            s.part(id, cell);
            const double shown = places_.shown(id, time);
            if (shown <= 0.0) continue;
            s.alpha = alpha * shown;
            const double lit = std::max(strong(id), variable.value.fresh(time));
            const double room = cell.left() - row.left() - stack * 0.4;
            const double name = std::min(s.theme.width(variable.label, kName, stack), room);
            s.fitted(variable.label, {row.left(), row.center.y}, kName, stack, s.theme.text, Sketch::Align::left, room);
            if (room - name > stack) s.fitted(variable.type, {row.left() + name + stack * 0.5, row.center.y}, kValue, stack * 0.85, s.theme.muted, Sketch::Align::left, room - name - stack * 0.5);
            const Color edge = blend(blend(s.theme.style("default"), s.theme.accent, lit), s.theme.danger, wrong(id));
            s.rect(cell, 8.0, blend(s.theme.background, s.theme.accent, 0.22 * lit), edge, 3.0 + 2.0 * std::max(lit, wrong(id)));
            variable.value.draw(s, time, cell.center, kValue, stack, s.theme.text, Sketch::Align::center, cell.size.x - stack * 0.8);
        }
        const double heap = heap_font_;
        for (const auto& [id, block] : blocks_) {
            const Box box = places_.at(id, time);
            s.part(id, box);
            const double shown = places_.shown(id, time);
            if (shown <= 0.0) continue;
            const double freed = block.freed.at(time);
            const double leaked = block.leaked.at(time);
            const double lit = std::max(strong(id), block.value.fresh(time));
            const Color edge = blend(blend(blend(blend(s.theme.ok, s.theme.line, freed), s.theme.warn, leaked), s.theme.accent, lit), s.theme.danger, wrong(id));
            s.alpha = alpha * shown;
            const Affine at = s.at;
            s.at = at * place(box.center, 0.0, {0.8 + 0.2 * shown, 0.8 + 0.2 * shown});
            const Box own{{}, box.size};
            s.rect(own, 14.0, blend(s.theme.panel, edge, 0.14 * (1.0 - freed) + 0.18 * lit), edge, 3.0 + 3.0 * std::max({lit, leaked, wrong(id)}));
            const double top = own.top() + heap * 0.95;
            const std::string note = freed > 0.5 ? "freed" : leaked > 0.5 ? "leaked" : "";
            const double note_width = note.empty() ? 0.0 : s.theme.width(note, kLabel, heap * 0.9) + heap * 0.6;
            s.fitted(block.label, {own.left() + heap * 0.6, top}, kValue, heap * 0.9, s.theme.muted, Sketch::Align::left, own.size.x - heap * 1.2 - note_width);
            if (!note.empty()) s.text(note, {own.right() - heap * 0.6, top}, kLabel, heap * 0.9, freed > 0.5 ? s.theme.muted : s.theme.warn, Sketch::Align::right);
            s.alpha = alpha * shown * (1.0 - 0.7 * freed);
            block.value.draw(s, time, {0.0, own.top() + heap * (addresses_ ? 2.4 : 2.35)}, kName, heap * 1.35, s.theme.text, Sketch::Align::center, own.size.x - heap);
            s.alpha = alpha * shown;
            if (addresses_) s.fitted(block.address, {0.0, own.bottom() - heap * 0.75}, kValue, heap * 0.9, s.theme.muted, Sketch::Align::center, own.size.x - heap);
            s.at = at;
        }
        s.alpha = alpha;
        for (const Arrow& each : arrows_) draw_arrow(s, time, each);
    }

private:
    struct Frame {
        std::string label;
        std::vector<std::string> variables;
    };
    struct Variable {
        std::string label;
        std::string type;
        Wording value;
        std::string frame;
    };
    struct Block {
        std::string label;
        std::string address;
        Wording value;
        Level freed;
        Level leaked;
        bool is_freed = false;
    };
    struct Arrow {
        std::string from;
        std::string to;
        Level drawn;
        std::vector<std::pair<Span, bool>> follows;  // And whether what it leads to is invalid.
    };
    struct Moment {
        Ticks start;
        Ticks end;
        std::vector<std::string> stack;
        std::map<std::string, Frame> frames;
        std::vector<std::string> heap;
    };

    Box stack_panel() const { return Box::of(-size_.x / 2.0, -size_.y / 2.0, size_.x * 0.46, size_.y); }
    Box heap_panel() const { return Box::of(size_.x * 0.12, -size_.y / 2.0, size_.x * 0.38, size_.y); }
    static Box cell_of(const Box& row) { return Box::of(row.center.x, row.top() + row.size.y * 0.09, row.size.x / 2.0, row.size.y * 0.82); }

    // ---- What happens, in order ----

    bool is_new(const ComponentAction* action, const std::string& id) {
        const bool taken = id == "stack" || id == "heap" || frames_.contains(id) || variables_.contains(id) || blocks_.contains(id);
        if (taken) plan_->wrong(action, action ? "E_COMPONENT_STATE" : "E_ID_DUPLICATE", "The diagram already has something called \"" + id + "\". IDs are not used twice, even after something is gone.");
        return !taken;
    }
    std::vector<std::string> living_variables() const {
        std::vector<std::string> out;
        for (const std::string& frame : stack_)
            for (const std::string& each : frames_.at(frame).variables) out.push_back(each);
        return out;
    }
    std::vector<std::string> all_of(std::vector<std::string> first, const std::vector<std::string>& second) const {
        first.insert(first.end(), second.begin(), second.end());
        return first;
    }
    Arrow* arrow_of(const std::string& variable) {
        const auto found = pointing_.find(variable);
        return found == pointing_.end() ? nullptr : &arrows_[found->second];
    }

    void add_variable(const ComponentAction* action, const std::string& frame, const Json& given) {
        const auto id = given["id"].get<std::string>();
        if (!is_new(action, id)) return;
        const std::string type = given.value("type", "");
        const std::string value = given.contains("value") ? text_of(given["value"]) : type.ends_with('*') ? kUnknown : "";
        frames_.at(frame).variables.push_back(id);
        variables_.emplace(id, Variable{given.value("label", id), type, Wording(value), frame});
    }

    void allocate(const ComponentAction* action, const Json& given) {
        const auto id = given["id"].get<std::string>();
        if (!is_new(action, id)) return;
        Block block;
        block.label = given.value("label", "");
        block.value = Wording(given.contains("value") ? text_of(given["value"]) : "");
        if (given.contains("address")) {
            block.address = given["address"].get<std::string>();
        } else {
            // Made up, but always the same.
            const std::size_t number = 0x5A10 + 0x20 * blocks_.size();
            for (std::size_t left = number; left > 0; left /= 16) block.address.insert(block.address.begin(), "0123456789ABCDEF"[left % 16]);
            block.address = "0x" + block.address;
        }
        heap_.push_back(id);
        blocks_.emplace(id, std::move(block));
    }

    void disconnect(const std::string& from, Ticks start, Ticks end) {
        if (Arrow* old = arrow_of(from)) old->drawn.to(0.0, start, end);
        pointing_.erase(from);
    }

    void connect(const ComponentAction* action, const std::string& from, const std::string& to) {
        if (!plan_->knows(action, "variable", from, living_variables()) || !plan_->knows(action, "block or variable", to, all_of(heap_, living_variables()))) return;
        if (from == to) return plan_->wrong(action, "E_PARAMS", "\"" + from + "\" cannot point to itself.");
        const Ticks start = action ? action->start : 0;
        const Ticks end = action ? action->end : 0;
        const bool moves = arrow_of(from) != nullptr;
        const Ticks middle = moves ? start + (end - start) / 3 : start;
        disconnect(from, start, middle);
        pointing_[from] = arrows_.size();
        Arrow arrow{from, to, Level(action ? 0.0 : 1.0), {}};
        if (action) arrow.drawn.to(1.0, middle, end);
        arrows_.push_back(std::move(arrow));
        const auto block = blocks_.find(to);
        const std::string shown = block != blocks_.end() && addresses_ ? block->second.address : "&" + (block != blocks_.end() ? to : variables_.at(to).label);
        if (action) variables_.at(from).value.to(shown, start, start + (end - start) / 2);
        else variables_.at(from).value = Wording(shown);
    }

    void play(const ComponentAction& action) {
        const Json& params = action.params;
        const Span when{action.start, action.end};
        const auto text = [&](const char* name) { return params[name].get<std::string>(); };
        const bool invalid_ok = params.contains("allow_invalid") && params["allow_invalid"].get<bool>();
        if (action.name == "push_frame") {
            const auto id = text("id");
            if (!is_new(&action, id)) return;
            stack_.push_back(id);
            frames_.emplace(id, Frame{params.value("label", id), {}});
        } else if (action.name == "pop_frame") {
            if (stack_.empty()) return plan_->wrong(&action, "E_COMPONENT_STATE", "The stack has no frame at this time.");
            if (params.contains("id") && stack_.back() != text("id")) return plan_->wrong(&action, "E_COMPONENT_STATE", "Only the newest frame can go, which is \"" + stack_.back() + "\" at this time.");
            const std::vector<std::string> gone = frames_.at(stack_.back()).variables;
            std::vector<std::string> cut = gone;
            for (const auto& [variable, index] : pointing_)
                if (std::find(gone.begin(), gone.end(), arrows_[index].to) != gone.end()) cut.push_back(variable);
            for (const std::string& each : cut) disconnect(each, action.start, action.end);
            stack_.pop_back();
        } else if (action.name == "add_variable") {
            if (plan_->knows(&action, "frame", text("frame"), stack_)) add_variable(&action, text("frame"), params);
        } else if (action.name == "set_value") {
            const auto id = text("id");
            if (!plan_->knows(&action, "variable or block", id, all_of(living_variables(), heap_))) return;
            if (const auto block = blocks_.find(id); block != blocks_.end()) {
                if (block->second.is_freed && !invalid_ok) return freed_problem(action, id);
                block->second.value.to(text_of(params["value"]), action.start, action.end);
            } else {
                variables_.at(id).value.to(text_of(params["value"]), action.start, action.end);
                disconnect(id, action.start, action.end);
            }
        } else if (action.name == "allocate") {
            allocate(&action, params);
        } else if (action.name == "free") {
            const auto id = text("id");
            if (!plan_->knows(&action, "block", id, heap_)) return;
            Block& block = blocks_.at(id);
            if (block.is_freed) {
                if (!invalid_ok) return plan_->wrong(&action, "E_COMPONENT_STATE", "\"" + id + "\" has already been freed. Set \"allow_invalid\" to show freeing it twice as a mistake.");
                mistakes_.emplace_back(id, when);
                return;
            }
            block.is_freed = true;
            block.freed.to(1.0, action.start, action.end);
        } else if (action.name == "connect_pointer") {
            connect(&action, text("from"), text("to"));
        } else if (action.name == "disconnect_pointer") {
            const auto id = text("from");
            if (!plan_->knows(&action, "variable", id, living_variables())) return;
            if (!arrow_of(id)) return plan_->wrong(&action, "E_COMPONENT_STATE", "\"" + id + "\" does not point to anything at this time.");
            disconnect(id, action.start, action.end);
            variables_.at(id).value.to(kNull, action.start, action.end);
        } else if (action.name == "dereference") {
            const auto id = text("pointer");
            if (!plan_->knows(&action, "variable", id, living_variables())) return;
            Arrow* arrow = arrow_of(id);
            if (!arrow) {
                if (!invalid_ok) return plan_->wrong(&action, "E_COMPONENT_STATE", "\"" + id + "\" does not point to anything at this time. Set \"allow_invalid\" to show this as a mistake.");
                mistakes_.emplace_back(id, when);
                return;
            }
            const auto block = blocks_.find(arrow->to);
            const bool freed = block != blocks_.end() && block->second.is_freed;
            if (freed && !invalid_ok) return freed_problem(action, arrow->to);
            arrow->follows.emplace_back(when, freed);
            (freed ? mistakes_ : marks_).emplace_back(id, when);
            (freed ? mistakes_ : marks_).emplace_back(arrow->to, Span{action.start + (action.end - action.start) * 2 / 5, action.end});
        } else if (action.name == "highlight") {
            if (plan_->knows(&action, "frame, variable or block", text("id"), all_of(all_of(stack_, living_variables()), heap_))) marks_.emplace_back(text("id"), when);
        } else if (action.name == "move_object") {
            const auto from = text("from");
            const auto to = text("to");
            if (!plan_->knows(&action, "variable", from, living_variables()) || !plan_->knows(&action, "variable", to, living_variables())) return;
            const Arrow* arrow = arrow_of(from);
            if (from == to || !arrow) return plan_->wrong(&action, "E_COMPONENT_STATE", from == to ? "An object cannot be moved to the variable that has it." : "\"" + from + "\" owns nothing that could be moved at this time.");
            const std::string what = arrow->to;
            if (what == to) return plan_->wrong(&action, "E_COMPONENT_STATE", "\"" + to + "\" is what \"" + from + "\" points to.");
            disconnect(from, action.start, action.start + (action.end - action.start) / 2);
            variables_.at(from).value.to(kNull, action.start, action.end);
            connect(&action, to, what);
        } else if (action.name == "mark_leaked") {
            const auto id = text("id");
            if (!plan_->knows(&action, "block", id, heap_)) return;
            Block& block = blocks_.at(id);
            if (block.is_freed) return freed_problem(action, id);
            for (const auto& [variable, index] : pointing_)
                if (arrows_[index].to == id) return plan_->wrong(&action, "E_COMPONENT_STATE", "\"" + id + "\" is not leaked: \"" + variable + "\" still points to it.");
            block.leaked.to(1.0, action.start, action.end);
        }
    }
    void freed_problem(const ComponentAction& action, const std::string& id) {
        plan_->wrong(&action, "E_COMPONENT_STATE", "\"" + id + "\" has already been freed at this time." + (action.name == "mark_leaked" ? "" : " Set \"allow_invalid\" to show this as a mistake."));
    }

    void remember(const ComponentAction* action) { moments_.push_back({action ? action->start : 0, action ? action->end : 0, stack_, frames_, heap_}); }

    // ---- Where everything is ----

    void arrange() {
        const double title = font_ * 2.0;
        const auto stack_height = [](const Moment& moment, double font) {
            double out = 0.0;
            for (const std::string& id : moment.stack) out += frame_height(moment.frames.at(id), font) + font * 0.5;
            return out;
        };
        // Few things are drawn larger than font_size, so that they use the room there is.
        const double largest = font_ * 1.75;
        stack_font_ = std::clamp(stack_panel().size.x / 10.5, font_, std::max(font_, largest));
        const double room = size_.y - title - font_ * 0.3;
        std::size_t blocks = 1;
        for (const Moment& moment : moments_) {
            // The height grows in step with the font.
            const double needed = stack_height(moment, 1.0);
            if (needed > 0.0) stack_font_ = std::min(stack_font_, std::max(room, 1.0) / needed);
            blocks = std::max(blocks, moment.heap.size());
        }
        // Blocks go in one column, or in two if that lets them be larger.
        const double block_lines = addresses_ ? 4.6 : 3.4;
        const auto font_for = [&](std::size_t columns) {
            const auto rows = static_cast<double>((blocks + columns - 1) / columns);
            return std::min({largest, room / rows / (block_lines + 0.5), heap_panel().size.x / static_cast<double>(columns) / 7.0});
        };
        const std::size_t columns = font_for(2) > font_for(1) * 1.05 ? 2 : 1;
        heap_font_ = font_for(columns);

        const Box stack = stack_panel();
        const Box heap = heap_panel();
        for (const Moment& moment : moments_) {
            Glide::Layout layout;
            double y = stack.top() + title;
            const double inset = font_ * 0.6;
            for (const std::string& id : moment.stack) {
                const Frame& frame = moment.frames.at(id);
                const Box box = Box::of(stack.left() + inset, y, stack.size.x - 2.0 * inset, frame_height(frame, stack_font_));
                layout.emplace(id, box);
                for (std::size_t i = 0; i < frame.variables.size(); ++i)
                    layout.emplace(frame.variables[i], Box::of(box.left() + stack_font_ * 0.6, y + stack_font_ * (1.7 + 2.0 * static_cast<double>(i)), box.size.x - stack_font_ * 1.2, stack_font_ * 2.0));
                y += box.size.y + stack_font_ * 0.5;
            }
            const double pitch = heap_font_ * (block_lines + 0.5);
            const double width = (heap.size.x - inset * static_cast<double>(columns + 1)) / static_cast<double>(columns);
            for (std::size_t i = 0; i < moment.heap.size(); ++i)
                layout.emplace(moment.heap[i], Box::of(heap.left() + inset + (width + inset) * static_cast<double>(i % columns), heap.top() + title + pitch * static_cast<double>(i / columns), width, heap_font_ * block_lines));
            places_.add(moment.start, moment.end, std::move(layout));
        }
        moments_.clear();
    }
    static double frame_height(const Frame& frame, double font) { return font * (1.9 + 2.0 * static_cast<double>(frame.variables.size())); }

    void draw_arrow(Sketch& s, Ticks time, const Arrow& each) const {
        const double drawn = each.drawn.at(time);
        const Box from = cell_of(places_.at(each.from, time));
        const auto block = blocks_.find(each.to);
        std::vector<Vec2> points;
        const Vec2 start{from.right(), from.center.y};
        if (block != blocks_.end()) {
            const Box to = places_.at(each.to, time);
            const Vec2 end{to.left() - 4.0, to.center.y};
            const double bend = std::max(40.0, (end.x - start.x) * 0.5);
            points = curve(start, {start.x + bend, start.y}, {end.x - bend, end.y}, end);
        } else {
            // To another variable: around the right side of the stack.
            const Box to = cell_of(places_.at(each.to, time));
            const Vec2 end{to.right() + 4.0, to.center.y};
            const double bend = size_.x * 0.09;
            points = curve(start, {start.x + bend, start.y}, {end.x + bend, end.y}, end);
        }
        const Route route(points);
        double strong = 0.0;
        double bad = block != blocks_.end() ? block->second.freed.at(time) : 0.0;
        for (const auto& [when, invalid] : each.follows) strong = std::max(strong, during(time, when.start, when.end));
        const Color color = blend(blend(s.theme.accent, s.theme.danger, bad), s.theme.text, strong * (1.0 - bad) * 0.4);
        const double width = std::max(5.0, font_ * 0.16) * (1.0 + 0.5 * strong);
        if (drawn > 0.0) s.ellipse({start, {width * 2.6, width * 2.6}}, faded(color, std::min(1.0, drawn * 4.0)));
        arrow(s, route, color, width, drawn);
        for (const auto& [when, invalid] : each.follows) {
            const double part = linear(time, when.start, when.start + (when.end - when.start) / 2);
            if (time <= when.start || part >= 1.0) continue;
            const double size = width * 3.6;
            s.ellipse({route.at(part), {size, size}}, invalid ? s.theme.danger : s.theme.text, s.theme.background, 3.0);
        }
        s.part("pointer_" + each.from, {route.at(0.5), {font_, font_}});
    }

    const ComponentPlan* plan_;  // Only while the constructor runs.
    Vec2 size_;
    double font_ = 0.0;
    double stack_font_ = 0.0;
    double heap_font_ = 0.0;
    bool addresses_ = true;
    std::vector<std::string> stack_;  // Oldest frame first. During the constructor, what there is now.
    std::vector<std::string> heap_;
    std::map<std::string, std::size_t> pointing_;  // By variable, its present arrow.
    std::map<std::string, Frame> frames_;
    std::map<std::string, Variable> variables_;
    std::map<std::string, Block> blocks_;
    std::vector<Arrow> arrows_;
    std::vector<std::pair<std::string, Span>> marks_;
    std::vector<std::pair<std::string, Span>> mistakes_;
    std::vector<Moment> moments_;
    Glide places_;
};

const char* const kId = R"json({ "type": "string", "pattern": "^[a-z][a-z0-9_]*$" })json";

}  // namespace

ComponentType memory_stack_heap_type() {
    ComponentType out;
    out.id = "memory.stack_heap";
    out.description = "Stack frames with variables on the left, heap blocks on the right, and arrows for pointers. It knows what is alive: using something that was freed is an error unless allow_invalid says that the mistake is the point.";
    const Json id = Json::parse(kId);
    const Json value = Json::parse(R"json({ "anyOf": [ { "type": "string", "maxLength": 60 }, { "type": "number" } ] })json");
    const Json text = Json::parse(R"json({ "type": "string", "maxLength": 60 })json");
    const Json address = Json::parse(R"json({ "type": "string", "maxLength": 20, "description": "Made up if left out." })json");
    const Json allow = Json::parse(R"json({ "type": "boolean", "default": false, "description": "Draws a mistake in red instead of refusing it." })json");
    const auto object = [](Json properties, Json required) { return Json{{"type", "object"}, {"additionalProperties", false}, {"required", std::move(required)}, {"properties", std::move(properties)}}; };
    const auto needs = [](std::initializer_list<const char*> names) {
        Json list = Json::array();
        for (const char* name : names) list.push_back(name);
        return list;
    };
    const auto list_of = [](Json items, int most) { return Json{{"type", "array"}, {"maxItems", most}, {"default", Json::array()}, {"items", std::move(items)}}; };
    const Json variable = object({{"id", id}, {"type", text}, {"label", text}, {"value", value}, {"points_to", id}}, needs({"id"}));
    const Json block = object({{"id", id}, {"label", text}, {"value", value}, {"address", address}}, needs({"id"}));
    Json frame_variables = list_of(variable, 20);
    frame_variables.erase("default");
    const Json frame = object({{"id", id}, {"label", text}, {"variables", frame_variables}}, needs({"id"}));
    const auto number = [](double low, double high, double fallback) { return Json{{"type", "number"}, {"minimum", low}, {"maximum", high}, {"default", fallback}}; };
    out.props = object({{"stack_frames", list_of(frame, 12)}, {"blocks", list_of(block, 24)}, {"width", number(300, 4000, 1400)}, {"height", number(200, 4000, 760)}, {"font_size", number(12, 200, 36)},
                        {"show_addresses", {{"type", "boolean"}, {"default", true}}}},
                       needs({}));
    out.example = Json::parse(R"json({ "stack_frames": [ { "id": "main", "label": "main()", "variables": [ { "id": "count", "type": "int", "value": 3 } ] } ] })json");
    out.parts = {"stack", "heap", "<id of a frame, variable or block>", "pointer_<variable>"};
    const auto params = [](const char* json) { return Json::parse(json); };
    out.actions = {
        {"push_frame", "Puts a new frame below the others.", object({{"id", id}, {"label", text}}, needs({"id"})), params(R"json({ "id": "load", "label": "load()" })json")},
        {"add_variable", "Adds a variable to a frame. A pointer without a value shows \"?\".", object({{"frame", id}, {"id", id}, {"type", text}, {"label", text}, {"value", value}}, needs({"frame", "id"})),
         params(R"json({ "frame": "main", "id": "p", "type": "int*", "label": "p" })json")},
        {"allocate", "Puts a new block on the heap.", block, params(R"json({ "id": "block_a", "label": "int", "value": 42, "address": "0x5A10" })json")},
        {"connect_pointer", "Lets a variable point to a block or another variable.", object({{"from", id}, {"to", id}}, needs({"from", "to"})), params(R"json({ "from": "p", "to": "block_a" })json")},
        {"dereference", "Follows a pointer to what it points to.", object({{"pointer", id}, {"allow_invalid", allow}}, needs({"pointer"})), params(R"json({ "pointer": "p" })json")},
        {"set_value", "Changes the value of a variable or block.", object({{"id", id}, {"value", value}, {"allow_invalid", allow}}, needs({"id", "value"})), params(R"json({ "id": "block_a", "value": 7 })json")},
        {"highlight", "Lights something up during the clip.", object({{"id", id}}, needs({"id"})), params(R"json({ "id": "count" })json")},
        {"pop_frame", "Removes the newest frame with its variables.", object({{"id", id}}, needs({})), params(R"json({ "id": "load" })json")},
        {"move_object", "Hands what one variable points to over to another, as std::move does. The first becomes nullptr.", object({{"from", id}, {"to", id}}, needs({"from", "to"})),
         params(R"json({ "from": "p", "to": "count" })json")},
        {"disconnect_pointer", "Makes a pointer nullptr.", object({{"from", id}}, needs({"from"})), params(R"json({ "from": "count" })json")},
        {"mark_leaked", "Marks a block that nothing points to any more.", object({{"id", id}}, needs({"id"})), params(R"json({ "id": "block_a" })json")},
        {"free", "Frees a block. It stays visible in grey, and pointers to it turn red.", object({{"id", id}, {"allow_invalid", allow}}, needs({"id"})), params(R"json({ "id": "block_a" })json")}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<StackHeap>(plan); };
    return out;
}

}  // namespace ae
