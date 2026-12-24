#include "compile/tracks.h"

#include <algorithm>

namespace ae {

struct Binding {
    const char* property;
    bool in_transform;
    // Empty if the object does not have the property at all, such as a shape without a stroke.
    std::optional<Value> (*read)(const Transform&, const NodeContent&);
    void (*write)(Transform&, NodeContent&, const Value&);
};

namespace {

template <auto Member>
constexpr Binding transform_binding(const char* property) {
    return {property, true, [](const Transform& t, const NodeContent&) -> std::optional<Value> { return Value(t.*Member); },
            [](Transform& t, NodeContent&, const Value& value) { t.*Member = std::get<std::remove_cvref_t<decltype(t.*Member)>>(value); }};
}

template <auto Axis>
constexpr Binding position_binding(const char* property) {
    return {property, true, [](const Transform& t, const NodeContent&) -> std::optional<Value> { return Value(t.position.*Axis); },
            [](Transform& t, NodeContent&, const Value& value) { t.position.*Axis = std::get<double>(value); }};
}

template <typename T>
struct Plain {
    using Type = T;
};
template <typename T>
struct Plain<std::optional<T>> {
    using Type = T;
};

// A member of one kind of content, stored as it is or in an optional.
template <typename Data, auto Member>
constexpr Binding content_binding(const char* property) {
    using Stored = std::remove_cvref_t<decltype(std::declval<Data&>().*Member)>;
    return {property, false,
            [](const Transform&, const NodeContent& content) -> std::optional<Value> {
                const Stored& stored = std::get<Data>(content).*Member;
                if constexpr (std::is_same_v<Stored, typename Plain<Stored>::Type>) return Value(stored);
                else return stored ? std::optional<Value>(*stored) : std::nullopt;
            },
            [](Transform&, NodeContent& content, const Value& value) { std::get<Data>(content).*Member = std::get<typename Plain<Stored>::Type>(value); }};
}

constexpr Binding kTransform[] = {position_binding<&Vec2::x>("position.x"),        position_binding<&Vec2::y>("position.y"),
                                  transform_binding<&Transform::rotation>("rotation"), transform_binding<&Transform::scale>("scale"),
                                  transform_binding<&Transform::opacity>("opacity"),   transform_binding<&Transform::visible>("visible")};

constexpr Binding kShape[] = {content_binding<ShapeData, &ShapeData::fill>("fill"),
                              content_binding<ShapeData, &ShapeData::stroke>("stroke"),
                              content_binding<ShapeData, &ShapeData::stroke_width>("stroke_width"),
                              content_binding<ShapeData, &ShapeData::size>("size"),
                              content_binding<ShapeData, &ShapeData::corner_radius>("corner_radius"),
                              content_binding<ShapeData, &ShapeData::points>("points"),
                              content_binding<ShapeData, &ShapeData::trim_start>("trim_start"),
                              content_binding<ShapeData, &ShapeData::trim_end>("trim_end")};

constexpr Binding kText[] = {content_binding<TextData, &TextData::text>("text"),
                             content_binding<TextData, &TextData::color>("color"),
                             content_binding<TextData, &TextData::reveal>("reveal"),
                             {"size", false, [](const Transform&, const NodeContent& content) -> std::optional<Value> { return Value(std::get<TextData>(content).size); },
                              [](Transform&, NodeContent& content, const Value& value) {
                                  auto& text = std::get<TextData>(content);
                                  const double size = std::get<double>(value);
                                  text.line_height *= size / text.size;  // Line spacing is relative to the size.
                                  text.size = size;
                              }}};

constexpr Binding kSprite[] = {
    {"tint", false,
     [](const Transform&, const NodeContent& content) -> std::optional<Value> { return Value(std::get<SpriteData>(content).tint.value_or(Color{0xFFFFFFFFu})); },
     [](Transform&, NodeContent& content, const Value& value) { std::get<SpriteData>(content).tint = std::get<Color>(value); }},
    {"frame", false, [](const Transform&, const NodeContent& content) -> std::optional<Value> { return Value(static_cast<double>(std::get<SpriteData>(content).frame)); },
     [](Transform&, NodeContent& content, const Value& value) {
         auto& sprite = std::get<SpriteData>(content);
         sprite.frame = std::clamp(static_cast<int>(std::get<double>(value)), 0, sprite.frames - 1);
     }}};

const Binding* find_binding(const NodeContent& content, const std::string& property) {
    const auto search = [&](const auto& list) -> const Binding* {
        const auto found = std::find_if(std::begin(list), std::end(list), [&](const Binding& b) { return property == b.property; });
        return found == std::end(list) ? nullptr : found;
    };
    if (const Binding* found = search(kTransform)) return found;
    if (std::holds_alternative<ShapeData>(content)) return search(kShape);
    if (std::holds_alternative<TextData>(content)) return search(kText);
    if (std::holds_alternative<SpriteData>(content)) return search(kSprite);
    return nullptr;
}

// What an object without a value starts from: the same colour, invisible.
Value unset_value(const Value& to) {
    Value out = to;
    if (auto* color = std::get_if<Color>(&out)) color->argb &= 0x00FFFFFFu;
    return out;
}

void append(Track& track, const PrimitiveClip& clip, const catalog::Property& property, const std::optional<Value>& own) {
    // A clip on "position" drives "position.x" and "position.y", one track each.
    const bool split = clip.property != property.path;
    const auto parsed = [&](const Json& json) {
        return parse_value(split ? json[property.path.ends_with(".x") ? 0 : 1] : json, property.type);
    };
    const Mix how = parse_mix(clip.interpolation, property);
    const auto hold = [&](const PrimitiveClip::Key& key) {
        const Value value = parsed(*key.value);
        const Ticks at = ticks_from_ms(key.time_ms);
        track.segments.push_back({at, at, value, value, {}, how});
    };
    // Keys that do not mix keep their value until the next key. A tween that does not mix jumps at its start.
    if (clip.kind == PrimitiveClip::Kind::set || (clip.kind == PrimitiveClip::Kind::keyframes && how == Mix::discrete)) {
        for (const PrimitiveClip::Key& key : clip.keys) hold(key);
        return;
    }
    for (std::size_t i = 0; i + 1 < clip.keys.size(); ++i) {
        const PrimitiveClip::Key& key = clip.keys[i];
        const PrimitiveClip::Key& next = clip.keys[i + 1];
        Segment segment;
        segment.start = ticks_from_ms(key.time_ms);
        segment.end = ticks_from_ms(next.time_ms);
        segment.to = parsed(*next.value);
        if (key.value) segment.from = parsed(*key.value);
        else if (const auto before = track.at(segment.start)) segment.from = *before;
        else if (own) segment.from = *own;
        else segment.from = unset_value(segment.to);
        segment.easing = parse_easing(key.easing);
        segment.mix = how;
        track.segments.push_back(std::move(segment));
    }
}

}  // namespace

void add_tracks(Node& node, const std::vector<catalog::Property>& properties, const std::vector<PrimitiveClip>& clips, std::set<std::string>& used) {
    std::vector<const PrimitiveClip*> mine;
    for (const PrimitiveClip& clip : clips)
        if (clip.target == node.id) mine.push_back(&clip);
    if (mine.empty()) return;
    for (const catalog::Property& property : properties) {
        const Binding* binding = find_binding(node.content, property.path);
        if (!binding) continue;
        NodeTrack out{binding, {}};
        out.track.property = property.path;
        if (property.minimum) out.track.minimum = *property.minimum;
        if (property.maximum) out.track.maximum = *property.maximum;
        const std::optional<Value> own = binding->read(node.transform, node.content);
        const bool axis = property.path == "position.x" || property.path == "position.y";
        for (const PrimitiveClip* clip : mine) {
            if (clip->property != property.path && !(axis && clip->property == "position")) continue;
            append(out.track, *clip, property, own);
            used.insert(clip->id);
        }
        if (!out.track.segments.empty()) node.tracks.push_back(std::move(out));
    }
}

NodeState Node::at(Ticks time) const {
    NodeState out{transform, std::nullopt};
    NodeContent unused;
    for (const auto& [binding, track] : tracks) {
        const std::optional<Value> value = track.at(time);
        if (!value) continue;
        if (!binding->in_transform && !out.changed) out.changed = content;
        binding->write(out.transform, binding->in_transform ? unused : *out.changed, *value);
    }
    return out;
}

}  // namespace ae
