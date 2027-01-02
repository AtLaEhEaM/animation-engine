// diagram.flowchart and diagram.graph.
#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>

#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kLabel = "inter_semibold";

struct Edge {
    std::size_t from = 0;
    std::size_t to = 0;
    std::string label;
};

struct Net {
    std::vector<std::string> ids;
    std::vector<std::string> labels;
    std::vector<std::string> kinds;
    std::vector<Edge> edges;

    std::optional<std::size_t> find(const std::string& id) const {
        const auto found = std::find(ids.begin(), ids.end(), id);
        return found == ids.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - ids.begin()));
    }
};

Net read_net(const ComponentPlan& plan) {
    Net net;
    for (const Json& node : plan.props["nodes"]) {
        const auto id = node["id"].get<std::string>();
        if (net.find(id)) plan.wrong(nullptr, "E_ID_DUPLICATE", "Two nodes are called \"" + id + "\".");
        net.ids.push_back(id);
        net.labels.push_back(node.value("label", id));
        net.kinds.push_back(node.value("kind", "process"));
    }
    for (const Json& edge : plan.props["edges"]) {
        const auto end = [&](const char* which) -> std::optional<std::size_t> {
            const auto name = edge[which].get<std::string>();
            const auto found = net.find(name);
            if (!found) plan.report({nullptr, "E_REF_UNKNOWN", "An edge names the node \"" + name + "\", which does not exist.", name, net.ids});
            return found;
        };
        const auto from = end("from");
        const auto to = end("to");
        if (from && to && *from == *to) plan.wrong(nullptr, "E_PARAMS", "The edge from \"" + net.ids[*from] + "\" leads back to the same node.");
        else if (from && to) net.edges.push_back({*from, *to, edge.value("label", "")});
    }
    return net;
}

// Puts each node in a layer after all nodes that lead to it, ignoring edges that close a loop, and orders
// layers so that few edges cross. Gives each node its layer and its place in it.
struct Layered {
    std::vector<std::vector<std::size_t>> layers;
    std::vector<std::size_t> layer_of;
    std::vector<bool> back;  // By edge.
};

Layered arrange(const Net& net) {
    Layered out;
    const std::size_t count = net.ids.size();
    out.layer_of.assign(count, 0);
    out.back.assign(net.edges.size(), false);
    // Depth first, in the order of the file: an edge to a node that is still open closes a loop.
    std::vector<int> state(count, 0);
    std::vector<std::size_t> finished;
    const auto visit = [&](const auto& self, std::size_t node) -> void {
        state[node] = 1;
        for (std::size_t e = 0; e < net.edges.size(); ++e) {
            if (net.edges[e].from != node) continue;
            const std::size_t next = net.edges[e].to;
            if (state[next] == 1) out.back[e] = true;
            else if (state[next] == 0) self(self, next);
        }
        state[node] = 2;
        finished.push_back(node);
    };
    for (std::size_t i = 0; i < count; ++i)
        if (state[i] == 0) visit(visit, i);
    for (auto node = finished.rbegin(); node != finished.rend(); ++node)
        for (std::size_t e = 0; e < net.edges.size(); ++e)
            if (net.edges[e].from == *node && !out.back[e]) out.layer_of[net.edges[e].to] = std::max(out.layer_of[net.edges[e].to], out.layer_of[*node] + 1);
    for (std::size_t i = 0; i < count; ++i) {
        out.layers.resize(std::max(out.layers.size(), out.layer_of[i] + 1));
        out.layers[out.layer_of[i]].push_back(i);
    }
    std::vector<double> rank(count, 0.0);
    const auto number = [&](const std::vector<std::size_t>& layer) {
        for (std::size_t i = 0; i < layer.size(); ++i) rank[layer[i]] = (static_cast<double>(i) + 0.5) / static_cast<double>(layer.size());
    };
    for (const auto& layer : out.layers) number(layer);
    for (int sweep = 0; sweep < 6; ++sweep) {
        const bool down = sweep % 2 == 0;
        for (std::size_t step = 1; step < out.layers.size(); ++step) {
            auto& layer = out.layers[down ? step : out.layers.size() - 1 - step];
            std::map<std::size_t, double> wish;
            for (const std::size_t node : layer) {
                double sum = 0.0;
                double weight = 0.0;
                for (const Edge& edge : net.edges) {
                    if (edge.from != node && edge.to != node) continue;
                    const std::size_t other = edge.from == node ? edge.to : edge.from;
                    if (down ? out.layer_of[other] >= out.layer_of[node] : out.layer_of[other] <= out.layer_of[node]) continue;
                    sum += rank[other];
                    weight += 1.0;
                }
                wish[node] = weight > 0.0 ? sum / weight : rank[node];
            }
            std::stable_sort(layer.begin(), layer.end(), [&](std::size_t a, std::size_t b) { return wish[a] < wish[b]; });
            number(layer);
        }
    }
    return out;
}

struct Span {
    Ticks start;
    Ticks end;
};

// A route through some nodes that lights up as a token passes.
struct Walk {
    Span when;
    std::vector<std::size_t> nodes;
    std::vector<std::size_t> edges;
};

// What the two share: which nodes are revealed when, and walks along edges.
struct NetPlayer {
    Net net;
    bool directed = true;
    std::vector<std::optional<Span>> reveal;
    std::vector<Walk> walks;

    explicit NetPlayer(const ComponentPlan& plan) : net(read_net(plan)), reveal(net.ids.size()) {}

    void show(std::size_t node, Span when) {
        if (!reveal[node]) reveal[node] = when;
    }
    double shown(std::size_t node, Ticks time) const { return reveal[node] ? eased(time, reveal[node]->start, reveal[node]->end) : 1.0; }
    // An edge is drawn when both of its ends are there.
    double drawn(const Edge& edge, Ticks time) const {
        Span when{0, 0};
        for (const std::size_t end : {edge.from, edge.to})
            if (reveal[end]) when = {std::max(when.start, reveal[end]->start), std::max(when.end, reveal[end]->end)};
        return when.end == 0 ? 1.0 : eased(time, when.start + (when.end - when.start) / 2, when.end);
    }
    void add_walk(const ComponentPlan& plan, const ComponentAction& action) {
        Walk walk{{action.start, action.end}, {}, {}};
        for (const Json& each : action.params["path"]) {
            const auto name = each.get<std::string>();
            if (!plan.knows(&action, "node", name, net.ids)) return;
            const std::size_t node = *net.find(name);
            if (!walk.nodes.empty()) {
                const std::size_t before = walk.nodes.back();
                const auto edge = std::find_if(net.edges.begin(), net.edges.end(), [&](const Edge& e) { return (e.from == before && e.to == node) || (!directed && e.from == node && e.to == before); });
                if (edge == net.edges.end()) return plan.wrong(&action, "E_PARAMS", "No edge leads from \"" + net.ids[before] + "\" to \"" + name + "\".");
                walk.edges.push_back(static_cast<std::size_t>(edge - net.edges.begin()));
            }
            walk.nodes.push_back(node);
        }
        walks.push_back(std::move(walk));
    }
    // How bright a node or edge is because of a walk, and where the token of each running walk is.
    double lit_node(std::size_t node, Ticks time) const {
        double out = 0.0;
        for (const Walk& walk : walks)
            for (std::size_t i = 0; i < walk.nodes.size(); ++i)
                if (walk.nodes[i] == node) out = std::max(out, reached(walk, time, static_cast<double>(i)));
        return out;
    }
    double lit_edge(std::size_t edge, Ticks time) const {
        double out = 0.0;
        for (const Walk& walk : walks)
            for (std::size_t i = 0; i < walk.edges.size(); ++i)
                if (walk.edges[i] == edge) out = std::max(out, reached(walk, time, static_cast<double>(i) + 0.5));
        return out;
    }
    void draw_tokens(Sketch& s, Ticks time, const std::vector<Route>& routes, double size) const {
        for (const Walk& walk : walks) {
            const double at = position(walk, time);
            if (time < walk.when.start || time >= walk.when.end || at >= static_cast<double>(walk.edges.size())) continue;
            const auto leg = static_cast<std::size_t>(at);
            const double part = std::clamp((at - static_cast<double>(leg) - 0.15) / 0.7, 0.0, 1.0);
            const bool reversed = net.edges[walk.edges[leg]].from != walk.nodes[leg];
            s.ellipse({routes[walk.edges[leg]].at(reversed ? 1.0 - part : part), {size, size}}, s.theme.accent, s.theme.background, size * 0.12);
        }
    }

private:
    // The walk takes the first 80% of the clip, so that its last node can be seen.
    static double position(const Walk& walk, Ticks time) { return linear(time, walk.when.start, walk.when.start + (walk.when.end - walk.when.start) * 4 / 5) * static_cast<double>(walk.edges.size()); }
    static double reached(const Walk& walk, Ticks time, double place) {
        if (time < walk.when.start) return 0.0;
        const double there = place == 0.0 ? eased(time, walk.when.start, walk.when.start + ticks_from_ms(150)) : std::clamp((position(walk, time) - place + 0.15) / 0.15, 0.0, 1.0);
        return there * (1.0 - eased(time, walk.when.end, walk.when.end + ticks_from_ms(300)));
    }
};

const char* const kPath = R"json({ "type": "object", "additionalProperties": false, "required": ["path"], "properties": { "path": { "type": "array", "minItems": 2, "maxItems": 60, "items": { "type": "string" }, "description": "IDs of nodes, each joined to the next by an edge." } } })json";
const char* const kNode = R"json({ "type": "object", "additionalProperties": false, "required": ["node"], "properties": { "node": { "type": "string" } } })json";
const char* const kEdges = R"json({ "type": "array", "maxItems": 80, "default": [], "items": { "type": "object", "additionalProperties": false, "required": ["from", "to"],
          "properties": { "from": { "type": "string" }, "to": { "type": "string" }, "label": { "type": "string", "maxLength": 60 } } } })json";

class Flowchart : public Component {
public:
    explicit Flowchart(const ComponentPlan& plan) : player_(plan) {
        const Net& net = player_.net;
        size_ = {plan.props["width"].get<double>(), plan.props["height"].get<double>()};
        font_ = plan.props["font_size"].get<double>();
        const bool down = plan.props["direction"] == "down";
        const Layered grid = arrange(net);

        // Worked out as if the chart went down, then turned if it goes right.
        const double along = down ? size_.y : size_.x;
        const double across = down ? size_.x : size_.y;
        std::size_t widest = 1;
        for (const auto& layer : grid.layers) widest = std::max(widest, layer.size());
        // Edges that go back or pass over a layer run in lanes on the far side.
        const auto outside = [&](std::size_t e) { return grid.back[e] || grid.layer_of[net.edges[e].to] > grid.layer_of[net.edges[e].from] + 1; };
        std::size_t lanes = 0;
        for (std::size_t e = 0; e < net.edges.size(); ++e) lanes += outside(e) ? 1 : 0;
        const double lane = std::min(font_ * 1.6, across * 0.3 / static_cast<double>(std::max<std::size_t>(lanes, 1)));
        const double room = across - lane * static_cast<double>(lanes);
        const Vec2 cell{room / static_cast<double>(widest), along / static_cast<double>(grid.layers.size())};
        double needed = 0.0;
        for (std::size_t i = 0; i < net.ids.size(); ++i) needed = std::max(needed, plan.theme.width(net.labels[i], kLabel, font_) + font_ * (net.kinds[i] == "decision" ? 3.0 : 1.6));
        const Vec2 most = down ? Vec2{cell.x * 0.86, cell.y * 0.62} : Vec2{cell.y * 0.72, cell.x * 0.8};
        const Vec2 node{std::min(needed, most.x), std::min(font_ * 2.4, most.y)};
        for (std::size_t i = 0; i < net.ids.size(); ++i) boxes_.push_back({{}, {node.x, net.kinds[i] == "decision" ? std::min(node.y * 1.45, most.y) : node.y}});
        for (std::size_t l = 0; l < grid.layers.size(); ++l)
            for (std::size_t i = 0; i < grid.layers[l].size(); ++i) {
                const double x = -across / 2.0 + room * (static_cast<double>(i) + 0.5) / static_cast<double>(grid.layers[l].size());
                const double y = -along / 2.0 + cell.y * (static_cast<double>(l) + 0.5);
                boxes_[grid.layers[l][i]].center = down ? Vec2{x, y} : Vec2{y, x};
            }
        std::size_t used = 0;
        const double gap = 6.0;
        for (std::size_t e = 0; e < net.edges.size(); ++e) {
            const auto turned = [&](const Box& box) { return down ? box : Box{{box.center.y, box.center.x}, {box.size.y, box.size.x}}; };
            const Box a = turned(boxes_[net.edges[e].from]);
            const Box b = turned(boxes_[net.edges[e].to]);
            std::vector<Vec2> points;
            if (outside(e)) {
                const double x = across / 2.0 - lane * (static_cast<double>(lanes - used++) - 0.5);
                points = {{a.right() + gap, a.center.y}, {x, a.center.y}, {x, b.center.y}, {b.right() + gap, b.center.y}};
            } else {
                const double middle = (a.bottom() + b.top()) / 2.0;
                points = {{a.center.x, a.bottom() + gap}, {a.center.x, middle}, {b.center.x, middle}, {b.center.x, b.top() - gap}};
                if (std::fabs(a.center.x - b.center.x) < 1.0) points = {points.front(), points.back()};
            }
            if (!down)
                for (Vec2& point : points) std::swap(point.x, point.y);
            routes_.emplace_back(points);
            // On the first stretch that is long enough, so that it is near the decision it answers.
            labels_.push_back(points.size() == 2 ? lerp(points[0], points[1], 0.45) : lerp(points[1], points[2], outside(e) ? 0.5 : 0.35));
        }

        for (const ComponentAction& action : plan.actions) {
            if (action.name == "reveal_node" && plan.knows(&action, "node", action.params["node"].get<std::string>(), net.ids))
                player_.show(*net.find(action.params["node"].get<std::string>()), {action.start, action.end});
            if (action.name == "reveal_all") {
                std::vector<std::size_t> order;
                for (const auto& layer : grid.layers)
                    for (const std::size_t each : layer)
                        if (!player_.reveal[each]) order.push_back(each);
                for (std::size_t i = 0; i < order.size(); ++i) {
                    const Turnaround when = stagger(action, i, order.size());
                    player_.show(order[i], {when.start, when.end});
                }
            }
            if (action.name == "walk_path") player_.add_walk(plan, action);
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const Net& net = player_.net;
        s.part("", {{}, size_});
        const double alpha = s.alpha;
        for (std::size_t e = 0; e < net.edges.size(); ++e) {
            const double drawn = player_.drawn(net.edges[e], time);
            const double lit = player_.lit_edge(e, time);
            arrow(s, routes_[e], blend(s.theme.muted, s.theme.accent, lit), 4.0 + 2.0 * lit, drawn);
            if (net.edges[e].label.empty()) continue;
            s.alpha = alpha * std::clamp(2.0 * drawn - 1.0, 0.0, 1.0);
            const double size = font_ * 0.85;
            s.rect({labels_[e], {s.theme.width(net.edges[e].label, kLabel, size) + size * 0.5, size * 1.2}}, size * 0.2, s.theme.background);
            s.text(net.edges[e].label, labels_[e], kLabel, size, s.theme.text);
            s.alpha = alpha;
        }
        for (std::size_t i = 0; i < boxes_.size(); ++i) {
            s.part(net.ids[i], boxes_[i]);
            const double shown = player_.shown(i, time);
            if (shown <= 0.0) continue;
            const Affine at = s.at;
            s.at = at * place(boxes_[i].center, 0.0, {0.8 + 0.2 * shown, 0.8 + 0.2 * shown});
            s.alpha = alpha * shown;
            const Box box{{}, boxes_[i].size};
            const std::string& kind = net.kinds[i];
            const double lit = player_.lit_node(i, time);
            const Color base = kind == "decision" ? s.theme.warn : kind == "start" || kind == "end" ? s.theme.ok : s.theme.style("default");
            const Color edge = blend(base, s.theme.accent, lit);
            const Color fill = blend(s.theme.panel, edge, 0.14 + 0.2 * lit);
            if (kind == "decision") s.polygon({{0.0, box.top()}, {box.right(), 0.0}, {0.0, box.bottom()}, {box.left(), 0.0}}, fill, edge, 3.0 + 2.0 * lit);
            else s.rect(box, kind == "process" ? 12.0 : box.size.y / 2.0, fill, edge, 3.0 + 2.0 * lit);
            const double text_width = box.size.x - font_ * (kind == "decision" ? 2.2 : 0.9);
            s.paragraph(net.labels[i], {{}, {text_width, box.size.y * (kind == "decision" ? 0.6 : 0.9)}}, kLabel, font_, s.theme.text);
            s.at = at;
            s.alpha = alpha;
        }
        player_.draw_tokens(s, time, routes_, font_ * 0.7);
    }

private:
    NetPlayer player_;
    Vec2 size_;
    double font_ = 0.0;
    std::vector<Box> boxes_;
    std::vector<Route> routes_;
    std::vector<Vec2> labels_;
};

class Graph : public Component {
public:
    explicit Graph(const ComponentPlan& plan) : player_(plan) {
        const Net& net = player_.net;
        const Json& props = plan.props;
        size_ = {props["width"].get<double>(), props["height"].get<double>()};
        font_ = props["font_size"].get<double>();
        node_ = props["node_size"].get<double>();
        player_.directed = props["directed"].get<bool>();
        const auto layout = props["layout"].get<std::string>();
        const std::size_t count = net.ids.size();
        if (layout == "manual") {
            for (const Json& node : props["nodes"]) {
                if (!node.contains("position")) plan.wrong(nullptr, "E_PARAMS", "With the layout \"manual\", every node needs a \"position\". " + node["id"].dump() + " has none.");
                centers_.push_back(node.contains("position") ? Vec2{node["position"][0].get<double>(), node["position"][1].get<double>()} : Vec2{});
            }
        } else if (layout == "circle") {
            for (std::size_t i = 0; i < count; ++i) {
                const math::SinCos turn = math::sincos_degrees(360.0 * static_cast<double>(i) / static_cast<double>(count) - 90.0);
                centers_.push_back({turn.cos * std::max(0.0, size_.x - node_) / 2.0, turn.sin * std::max(0.0, size_.y - node_) / 2.0});
            }
        } else {
            centers_.resize(count);
            const Layered grid = arrange(net);
            for (std::size_t l = 0; l < grid.layers.size(); ++l)
                for (std::size_t i = 0; i < grid.layers[l].size(); ++i)
                    centers_[grid.layers[l][i]] = {-size_.x / 2.0 + size_.x * (static_cast<double>(i) + 0.5) / static_cast<double>(grid.layers[l].size()),
                                                   -size_.y / 2.0 + size_.y * (static_cast<double>(l) + 0.5) / static_cast<double>(grid.layers.size())};
        }
        // Names that are too long for the circles turn all nodes into rounded boxes, as wide as their name.
        const bool boxes = std::any_of(net.labels.begin(), net.labels.end(), [&](const std::string& label) { return font_ >= node_ * 0.3 && plan.theme.width(label, kLabel, font_) > node_ * 0.9; });
        for (std::size_t i = 0; i < count; ++i) sizes_.push_back({boxes ? std::max(node_, plan.theme.width(net.labels[i], kLabel, font_) + font_ * 1.1) : node_, node_});
        boxes_ = boxes;
        // How far it is from the middle of a node to its edge, if one leaves it in this direction.
        const auto reach = [&](std::size_t node, double dx, double dy) {
            if (!boxes_) return node_ / 2.0;
            const double x = dx != 0.0 ? sizes_[node].x / 2.0 / std::fabs(dx) : 1e9;
            const double y = dy != 0.0 ? sizes_[node].y / 2.0 / std::fabs(dy) : 1e9;
            return std::min(x, y);
        };
        for (const Edge& edge : net.edges) {
            const Vec2 a = centers_[edge.from];
            const Vec2 b = centers_[edge.to];
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double length = std::sqrt(dx * dx + dy * dy);
            const double leave = length > 0.0 ? reach(edge.from, dx / length, dy / length) : 0.0;
            const double arrive = length > 0.0 ? reach(edge.to, dx / length, dy / length) : 0.0;
            if (length <= leave + arrive) {
                routes_.emplace_back(std::vector<Vec2>{});  // The nodes touch.
                continue;
            }
            const double part = (leave + 6.0) / length;
            const double rest = (arrive + 6.0) / length;
            // Two edges between the same nodes run side by side.
            const bool pair = player_.directed && std::any_of(net.edges.begin(), net.edges.end(), [&](const Edge& e) { return e.from == edge.to && e.to == edge.from; });
            const double aside = pair ? node_ * 0.16 / length : 0.0;
            const Vec2 shift{-dy * aside, dx * aside};
            routes_.emplace_back(std::vector<Vec2>{{a.x + dx * part + shift.x, a.y + dy * part + shift.y}, {b.x - dx * rest + shift.x, b.y - dy * rest + shift.y}});
        }

        visited_.assign(count, Level(0.0));
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "reveal") {
                std::vector<std::size_t> order;
                if (action.params.contains("nodes")) {
                    for (const Json& each : action.params["nodes"])
                        if (plan.knows(&action, "node", each.get<std::string>(), net.ids)) order.push_back(*net.find(each.get<std::string>()));
                } else {
                    for (std::size_t i = 0; i < count; ++i)
                        if (!player_.reveal[i]) order.push_back(i);
                }
                for (std::size_t i = 0; i < order.size(); ++i) {
                    const Turnaround when = stagger(action, i, order.size());
                    player_.show(order[i], {when.start, when.end});
                }
            }
            if (action.name == "visit" && plan.knows(&action, "node", action.params["node"].get<std::string>(), net.ids)) {
                const std::size_t node = *net.find(action.params["node"].get<std::string>());
                visited_[node].to(1.0, action.start, action.end);
                visits_.push_back({node, {action.start, action.end}});
            }
            if (action.name == "highlight_path") player_.add_walk(plan, action);
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const Net& net = player_.net;
        s.part("", {{}, size_});
        const double alpha = s.alpha;
        for (std::size_t e = 0; e < net.edges.size(); ++e) {
            const double lit = player_.lit_edge(e, time);
            const double drawn = player_.drawn(net.edges[e], time);
            arrow(s, routes_[e], blend(s.theme.muted, s.theme.accent, lit), 4.0 + 3.0 * lit, drawn, {false, player_.directed});
            if (net.edges[e].label.empty() || routes_[e].points().empty()) continue;
            const double size = font_ * 0.8;
            const Vec2 middle = routes_[e].at(0.5);
            s.alpha = alpha * std::clamp(2.0 * drawn - 1.0, 0.0, 1.0);
            s.rect({middle, {s.theme.width(net.edges[e].label, kLabel, size) + size * 0.5, size * 1.2}}, size * 0.2, s.theme.background);
            s.text(net.edges[e].label, middle, kLabel, size, s.theme.text);
            s.alpha = alpha;
        }
        for (std::size_t i = 0; i < centers_.size(); ++i) {
            const Box box{centers_[i], sizes_[i]};
            s.part(net.ids[i], box);
            const double shown = player_.shown(i, time);
            if (shown <= 0.0) continue;
            double size = 0.7 + 0.3 * shown;
            for (const auto& [node, when] : visits_)
                if (node == i) size *= 1.0 + 0.12 * during(time, when.start, when.end);
            const Color edge = blend(blend(s.theme.style("default"), s.theme.ok, visited_[i].at(time)), s.theme.accent, player_.lit_node(i, time));
            s.alpha = alpha * shown;
            const Color fill = blend(s.theme.panel, edge, 0.1 + 0.3 * std::max(visited_[i].at(time), player_.lit_node(i, time)));
            const Box shape{centers_[i], {sizes_[i].x * size, sizes_[i].y * size}};
            if (boxes_) s.rect(shape, shape.size.y * 0.35, fill, edge, 4.0);
            else s.ellipse(shape, fill, edge, 4.0);
            s.paragraph(net.labels[i], {centers_[i], {boxes_ ? sizes_[i].x - font_ * 0.6 : node_ * 0.8, node_ * 0.6}}, kLabel, font_, s.theme.text);
            s.alpha = alpha;
        }
        player_.draw_tokens(s, time, routes_, font_ * 0.6);
    }

private:
    NetPlayer player_;
    Vec2 size_;
    double font_ = 0.0;
    double node_ = 0.0;
    bool boxes_ = false;
    std::vector<Vec2> centers_;
    std::vector<Vec2> sizes_;
    std::vector<Route> routes_;
    std::vector<Level> visited_;
    std::vector<std::pair<std::size_t, Span>> visits_;
};

}  // namespace

ComponentType diagram_flowchart_type() {
    ComponentType out;
    out.id = "diagram.flowchart";
    out.description = "Boxes and arrows, arranged automatically. Decisions are diamonds; starts and ends are rounded.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["nodes"],
      "properties": {
        "nodes": { "type": "array", "minItems": 1, "maxItems": 30, "items": { "type": "object", "additionalProperties": false, "required": ["id", "label"],
          "properties": { "id": { "type": "string", "pattern": "^[a-z][a-z0-9_]*$" }, "label": { "type": "string", "maxLength": 120 },
                          "kind": { "type": "string", "enum": ["process", "decision", "start", "end"], "default": "process" } } } },
        "direction": { "type": "string", "enum": ["down", "right"], "default": "down" },
        "width": { "type": "number", "minimum": 100, "maximum": 4000, "default": 1200 },
        "height": { "type": "number", "minimum": 100, "maximum": 4000, "default": 800 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 34 }
      } })json");
    out.props["properties"]["edges"] = Json::parse(kEdges);
    out.example = {{"nodes",
                    {{{"id", "start"}, {"label", "Request"}, {"kind", "start"}},
                     {{"id", "check"}, {"label", "In cache?"}, {"kind", "decision"}},
                     {{"id", "load"}, {"label", "Read database"}},
                     {{"id", "store"}, {"label", "Store in cache"}},
                     {{"id", "answer"}, {"label", "Answer"}, {"kind", "end"}}}},
                   {"edges",
                    {{{"from", "start"}, {"to", "check"}},
                     {{"from", "check"}, {"to", "load"}, {"label", "no"}},
                     {{"from", "load"}, {"to", "store"}},
                     {{"from", "store"}, {"to", "answer"}},
                     {{"from", "check"}, {"to", "answer"}, {"label", "yes"}}}}};
    out.parts = {"<node id>"};
    out.actions = {{"reveal_node", "Brings a node in, with its edges to nodes already there. It is hidden before.", Json::parse(kNode), {{"node", "start"}}},
                   {"reveal_all", "Brings in all nodes that have not been revealed yet, one after another.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()},
                   {"walk_path", "Sends a token along edges and lights up what it passes.", Json::parse(kPath), {{"path", {"start", "check", "load", "store", "answer"}}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Flowchart>(plan); };
    return out;
}

ComponentType diagram_graph_type() {
    ComponentType out;
    out.id = "diagram.graph";
    out.description = "Nodes joined by edges, round or as boxes if their names are long, such as a tree or a network, in layers, on a circle or at given places.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["nodes"],
      "properties": {
        "nodes": { "type": "array", "minItems": 1, "maxItems": 60, "items": { "type": "object", "additionalProperties": false, "required": ["id"],
          "properties": { "id": { "type": "string", "pattern": "^[a-z][a-z0-9_]*$" }, "label": { "type": "string", "maxLength": 60, "description": "The ID, if left out." },
                          "position": { "type": "array", "minItems": 2, "maxItems": 2, "items": { "type": "number", "minimum": -4000, "maximum": 4000 }, "description": "From the middle of the graph. Only for the layout manual." } } } },
        "layout": { "type": "string", "enum": ["layered", "circle", "manual"], "default": "layered" },
        "directed": { "type": "boolean", "default": true },
        "node_size": { "type": "number", "minimum": 20, "maximum": 600, "default": 110 },
        "width": { "type": "number", "minimum": 100, "maximum": 4000, "default": 1200 },
        "height": { "type": "number", "minimum": 100, "maximum": 4000, "default": 700 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 38 }
      } })json");
    out.props["properties"]["edges"] = Json::parse(kEdges);
    out.example = {{"nodes", {{{"id", "a"}, {"label", "8"}}, {{"id", "b"}, {"label", "3"}}, {{"id", "c"}, {"label", "10"}}, {{"id", "d"}, {"label", "1"}}, {{"id", "e"}, {"label", "6"}}}},
                   {"edges", {{{"from", "a"}, {"to", "b"}}, {{"from", "a"}, {"to", "c"}}, {{"from", "b"}, {"to", "d"}}, {{"from", "b"}, {"to", "e"}}}},
                   {"width", 900},
                   {"height", 560}};
    out.parts = {"<node id>"};
    out.actions = {{"reveal", "Brings nodes in one after another, all of them if none are named. They are hidden before.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": { "nodes": { "type": "array", "minItems": 1, "maxItems": 60, "items": { "type": "string" } } } })json"), Json::object()},
                   {"visit", "Marks a node as visited. The mark stays.", Json::parse(kNode), {{"node", "a"}}},
                   {"highlight_path", "Sends a token along edges and lights up what it passes.", Json::parse(kPath), {{"path", {"a", "b", "e"}}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Graph>(plan); };
    return out;
}

}  // namespace ae
