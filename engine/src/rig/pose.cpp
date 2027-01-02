#include "rig/pose.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "core/hash.h"

namespace ae {
namespace {

constexpr double kTau = 2.0 * math::kPi;
constexpr int kLagSamples = 24;
constexpr std::int64_t kLagStepMs = 25;
constexpr double kLongestLag = 130.0;
constexpr std::int64_t kReleaseMs = 150;

double smooth(double x) { return ease({Easing::Kind::smooth_step}, x); }
double wave(double turns) { return math::sin(kTau * (turns - std::floor(turns))); }
double seconds(Ticks time) { return static_cast<double>(time) / static_cast<double>(kTicksPerSecond); }
double degrees(double radians) { return radians * (180.0 / math::kPi); }
double length(Vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
double short_turn(double angle) { return angle - 360.0 * std::floor((angle + 180.0) / 360.0); }
// Rises from 0 to 1 over the first part of a clip and falls again over the last.
double swell(double p, double rise, double fall) { return smooth(p / rise) * smooth((1.0 - p) / fall); }

struct Arm {
    double upper = 0.0;
    double lower = 0.0;
    double hand = 0.0;
    Grasp grasp = Grasp::relaxed;
};

// An arm on its way between two poses. On a long way the elbow folds and leads, and the hand stays near
// the body: a stretched arm would swing like a windmill. It folds the way the higher of the two poses does.
Arm swing(const Arm& from, const Arm& to, double p) {
    const Arm& high = std::fabs(from.upper) > std::fabs(to.upper) ? from : to;
    const double far = std::clamp((std::fabs(to.upper - from.upper) - 30.0) / 90.0, 0.0, 1.0);
    const double fold = (high.lower < 0.0 ? -42.0 : 42.0) * far * 4.0 * p * (1.0 - p);
    // The hand comes after the arm.
    const double drag = (to.upper > from.upper ? -26.0 : 26.0) * far * 4.0 * p * (1.0 - p);
    return {lerp(from.upper, to.upper, p), lerp(from.lower, to.lower, p) + fold, lerp(from.hand, to.hand, p) + drag, p < 0.5 ? from.grasp : to.grasp};
}

// Five segments, as angles from the x axis in degrees, clockwise.
struct Tentacle {
    std::array<double, 5> angle{};
    double stretch = 1.0;
    double sway = 1.0;  // Share of the resting motion.
};

// The values the channels control. Actions write their own; blending mixes two sets.
struct Controls {
    Vec2 root;
    Vec2 pelvis;
    double lean = 0.0;
    double stretch = 1.0;
    double stool = 0.0;
    Vec2 foot[2];  // Ankles, from below the character's position. 0 left, 1 right.
    double pitch[2] = {};
    Arm arm[2];
    double tilt = 0.0;
    double turn = 0.0;
    Vec2 look;
    std::array<Tentacle, 8> tentacle;
};

void blend(Controls& to, const Controls& from, channel::Mask mask, double p) {
    const auto mix_into = [&](double& a, double b) { a = lerp(a, b, p); };
    if (mask & channel::root) to.root = lerp(to.root, from.root, p);
    if (mask & channel::body) {
        to.pelvis = lerp(to.pelvis, from.pelvis, p);
        mix_into(to.lean, from.lean);
        mix_into(to.stretch, from.stretch);
    }
    if (mask & channel::legs) {
        mix_into(to.stool, from.stool);
        for (int i = 0; i < 2; ++i) {
            to.foot[i] = lerp(to.foot[i], from.foot[i], p);
            mix_into(to.pitch[i], from.pitch[i]);
        }
    }
    for (int i = 0; i < 2; ++i) {
        if (!(mask & (i == 0 ? channel::arm_left : channel::arm_right))) continue;
        to.arm[i] = swing(to.arm[i], from.arm[i], p);
    }
    if (mask & channel::head) {
        mix_into(to.tilt, from.tilt);
        mix_into(to.turn, from.turn);
    }
    if (mask & channel::eyes) to.look = lerp(to.look, from.look, p);
    for (std::size_t i = 0; i < 8; ++i) {
        if (!(mask & (channel::tentacle_1 << i))) continue;
        Tentacle& a = to.tentacle[i];
        const Tentacle& b = from.tentacle[i];
        // Whole turns are taken out once for the whole limb, so it swings the short way without a kink.
        const double whole = b.angle[0] - a.angle[0] - short_turn(b.angle[0] - a.angle[0]);
        for (std::size_t k = 0; k < 5; ++k) mix_into(a.angle[k], b.angle[k] - whole);
        mix_into(a.stretch, b.stretch);
        mix_into(a.sway, b.sway);
    }
}

// How strongly an action holds its channels: rising from its start, falling after its end.
double weight(const RigAction& action, Ticks time) {
    if (time < action.start || time >= action.end + action.blend_out) return 0.0;
    double out = 1.0;
    if (time < action.start + action.blend_in) out = smooth(static_cast<double>(time - action.start) / static_cast<double>(action.blend_in));
    if (time > action.end) out *= 1.0 - smooth(static_cast<double>(time - action.end) / static_cast<double>(action.blend_out));
    return out;
}

class Poser {
public:
    Poser(const Stage& stage, std::size_t node, const CharacterData& data, Ticks time)
        : stage_(stage), node_(node), data_(data), rig_(*data.rig), plan_(*data.plan), time_(time) {}

    CharacterPose pose() {
        side_ = facing_at(plan_, time_) >= 0.0 ? 1.0 : -1.0;
        const Vec2 root = root_at(time_);
        to_figure_ = (stage_.world_of(node_, time_) * place({}, 0.0, {side_, 1.0}) * place(root, 0.0)).inverse();

        now_ = resting(time_);
        constexpr channel::Mask first = channel::root | channel::body | channel::legs | channel::head | channel::eyes;
        run(first);
        run(~first);  // Arms and tentacles aim from where the body has put them.

        CharacterPose out;
        out.figure = place({}, 0.0, {facing_at(plan_, time_), 1.0}) * place(root, 0.0);
        const std::array<Vec2, 6> lag = lags();
        place_parts(out, lag);
        if (out.tentacles.empty()) place_tentacles(out, lag);
        out.face = face();
        out.look = data_.look.value_or(now_.look);
        out.turn = now_.turn;
        return out;
    }

private:
    // ---- What happens without any action ----

    double random(const char* stream, std::uint64_t index = 0) const { return noise(plan_.seed, plan_.object, stream, index); }

    Vec2 idle_root(Ticks time) const {
        if (rig_.walks() || !plan_.idle) return {};
        const double t = seconds(time);
        return {4.0 * wave(t / 5.3 + random("sway")), 10.0 * wave(t / 3.4 + random("bob"))};
    }

    Controls resting(Ticks time) const {
        Controls out;
        const double t = seconds(time);
        const double breath = plan_.idle ? wave(t / 3.6 + random("breath")) : 0.0;
        out.root = idle_root(time);
        out.stretch = 1.0 + 0.008 * breath;
        if (rig_.walks()) {
            out.pelvis = {0.0, 1.0};
            out.foot[0] = {24.0, 0.0};
            out.foot[1] = {-24.0, 0.0};
            out.arm[0] = {-9.0 - 1.2 * breath, -12.0 - 1.5 * breath, 0.0, Grasp::relaxed};
            out.arm[1] = {8.0 + 1.2 * breath, -16.0 - 1.5 * breath, 0.0, Grasp::relaxed};
            out.turn = 0.3;
            out.look = {0.2, 0.0};
            if (plan_.idle) {
                out.lean = 0.7 * wave(t / 6.1 + random("lean"));
                out.tilt = 1.3 * wave(t / 4.7 + random("tilt"));
                for (const RigAction& action : plan_.actions)
                    if (action.kind == RigAction::Kind::talk) out.tilt += 2.4 * weight(action, time) * wave(t / 0.95) * loudness(action);
            }
        } else {
            out.stretch = 1.0 + 0.014 * breath;
            out.turn = 0.2;
            out.look = {0.2, 0.0};
            for (std::size_t i = 0; i < rig_.tentacles.size(); ++i) out.tentacle[i] = rest_tentacle(i);
        }
        return out;
    }

    Tentacle rest_tentacle(std::size_t index) const {
        Tentacle out;
        const std::vector<Vec2>& points = rig_.tentacles[index].points;
        for (std::size_t k = 0; k < 5; ++k) {
            const Vec2 step = points[k + 1] - points[k];
            const double angle = degrees(math::atan2(step.y, step.x));
            out.angle[k] = k == 0 ? angle : out.angle[k - 1] + short_turn(angle - out.angle[k - 1]);
        }
        if (!plan_.idle) out.sway = 0.0;
        return out;
    }

    // ---- Actions ----

    void run(channel::Mask phase) {
        for (const bool spare : {true, false})
            for (const RigAction& action : plan_.actions) {
                if (action.start > time_) break;
                const channel::Mask mask = (spare ? action.spare : action.claimed) & phase;
                const double share = mask ? weight(action, time_) : 0.0;
                if (!(share > 0.0)) continue;
                Controls wanted = now_;
                perform(action, wanted);
                blend(now_, wanted, mask, share);
            }
    }

    // The offset of the whole character, which actions such as a jump change.
    Vec2 root_at(Ticks time) const {
        Vec2 out = idle_root(time);
        for (const RigAction& action : plan_.actions) {
            if (action.start > time) break;
            const double share = action.claimed & channel::root ? weight(action, time) : 0.0;
            if (share > 0.0) out = lerp(out, action_root(action, time, idle_root(time)), share);
        }
        return out;
    }

    Vec2 action_root(const RigAction& action, Ticks time, Vec2 idle) const {
        const double p = progress(action, time);
        if (action.kind == RigAction::Kind::floating) {
            const double t = seconds(time) / action.period;
            return {0.35 * action.amount * wave(t / 1.7), action.amount * wave(t)};
        }
        if (action.kind == RigAction::Kind::jump) {
            const double air = std::clamp((p - kTakeOff) / (kLanding - kTakeOff), 0.0, 1.0);
            const Vec2 base = rig_.walks() ? Vec2{} : idle;
            return {base.x, base.y - action.amount * 4.0 * air * (1.0 - air)};
        }
        if (action.kind == RigAction::Kind::float_to) return {idle.x, 0.6 * idle.y};
        return {};
    }

    static double progress(const RigAction& action, Ticks time) {
        return std::clamp(static_cast<double>(time - action.start) / static_cast<double>(action.end - action.start), 0.0, 1.0);
    }

    void perform(const RigAction& action, Controls& c) const {
        using enum RigAction::Kind;
        const double p = progress(action, time_);
        const double t = seconds(std::min(time_, action.end) - action.start);
        switch (action.kind) {
            case walk_to:
            case run_to: return gait(c, action.kind == run_to, action.steps * ease(action.easing, p), action.stride, action.steps > 0.0 ? swell(p, 0.12, 0.12) : 0.0);
            case walk:
            case run: {
                const double stride = action.kind == run ? kRunStride : kWalkStride;
                return gait(c, action.kind == run, action.amount * t / stride, stride, 1.0);
            }
            case float_to: {
                const double across = action.path.x == 0.0 ? 0.0 : std::fabs(action.path.x) / length(action.path);
                c.lean = 15.0 * across * math::sin(math::kPi * p);
                c.stretch = 1.0 + 0.05 * (1.0 - across) * math::sin(math::kPi * p);
                return;
            }
            case floating: return void(c.lean = 3.0 * ae::wave(seconds(time_) / action.period / 1.7 + 0.25));
            case look_at: return look(c, action);
            case point: return rig_.walks() ? point_arm(c, action, t) : point_tentacle(c, action, t);
            case wave_kind: return rig_.walks() ? wave_arm(c, action.limb, t) : wave_tentacle(c, static_cast<std::size_t>(action.limb), t);
            case gesture: return gesture_arms(c, action);
            case shrug: return shrug_all(c, p);
            case think: return rig_.walks() ? think_arm(c, action, t) : think_tentacle(c, action, t);
            case jump: return jump_all(c, p);
            case react: return rig_.walks() ? react_person(c, action, p, t) : react_octopus(c, action, p, t);
            case check_watch:
                c.arm[0] = {-34.0, 132.0 + 3.0 * ae::wave(t / 0.7), 0.0, Grasp::fist};
                c.tilt = 13.0;
                c.turn = 0.15;
                c.look = {-0.35, 0.9};
                return;
            case sit: return sit_down(c, action);
            case lean: return lean_back(c, action);
            case explain: return explain_all(c, action);
            default: return;
        }
    }

    // `steps` steps taken so far. Feet on the ground move back exactly as fast as the body moves forward.
    void gait(Controls& c, bool running, double steps, double stride, double strength) const {
        const double contact = running ? 0.3 : 0.5;  // Half the time on the ground, in steps.
        for (int foot = 0; foot < 2; ++foot) {
            // Where this foot is in its cycle of two steps. 0 is the middle of its time on the ground.
            const double cycle = (steps - foot - 0.5) / 2.0;
            const double at = 2.0 * (cycle - std::floor(cycle + 0.5));
            if (std::fabs(at) <= contact) {
                c.foot[foot] = {-stride * at, 0.0};
                c.pitch[foot] = 0.0;
            } else {
                const double u = ((at < 0.0 ? at + 2.0 : at) - contact) / (2.0 - 2.0 * contact);
                const double up = math::sin(math::kPi * u);
                c.foot[foot] = {stride * contact * (2.0 * smooth(u) - 1.0), -(running ? 78.0 : 34.0) * up * (1.0 - 0.35 * u) * strength};
                c.pitch[foot] = ((running ? 52.0 : 26.0) * math::sin(math::kPi * std::min(1.0, 1.5 * u)) - 15.0 * up * u) * strength;
            }
            // The arm swings against the leg on its side.
            const double swing = math::sin(math::kPi * at) * strength;
            Arm& arm = c.arm[foot];
            arm = running ? Arm{-52.0 * swing + 8.0, -98.0 + 12.0 * swing, 0.0, Grasp::fist} : Arm{-24.0 * swing, -16.0 - 9.0 * swing, 9.0 * swing, Grasp::relaxed};
        }
        const double bounce = math::cos(kTau * (steps - std::floor(steps)));
        c.pelvis = {0.0, running ? 22.0 - 14.0 * bounce * strength : 12.0 + 4.0 * bounce * strength};
        c.lean = (running ? 13.0 : 3.5) * strength;
        c.stretch = 1.0;
    }

    double sit_share(const RigAction& action) const { return smooth(static_cast<double>(time_ - action.start - action.travel) / static_cast<double>(ticks_from_ms(320))); }

    // Walking to the place, if the action has one, then taking the pose.
    void travel(Controls& c, const RigAction& action) const {
        if (action.steps <= 0.0 || time_ >= action.start + action.travel) return;
        const double p = static_cast<double>(time_ - action.start) / static_cast<double>(action.travel);
        gait(c, false, action.steps * ease(action.easing, p), action.stride, swell(p, 0.15, 0.15));
    }
    void sit_down(Controls& c, const RigAction& action) const {
        travel(c, action);
        const double p = sit_share(action);
        Controls seated = c;
        seated.pelvis = {-12.0, 104.0};
        seated.lean = 4.0;
        seated.stretch = 1.0;
        seated.stool = 1.0;
        seated.foot[0] = {104.0, 0.0};
        seated.foot[1] = {72.0, 0.0};
        seated.pitch[0] = seated.pitch[1] = 0.0;
        blend(c, seated, channel::body | channel::legs, p);
    }
    void lean_back(Controls& c, const RigAction& action) const {
        travel(c, action);
        Controls leaning = c;
        leaning.pelvis = {-16.0, 9.0};
        leaning.lean = -9.0;
        leaning.stretch = 1.0;
        leaning.foot[0] = {2.0, 0.0};
        leaning.foot[1] = {40.0, -6.0};
        leaning.pitch[0] = 0.0;
        leaning.pitch[1] = 24.0;
        blend(c, leaning, channel::body | channel::legs, sit_share(action));
    }

    void shrug_all(Controls& c, double p) const {
        const double e = swell(p, 0.25, 0.3);
        c.stretch = lerp(c.stretch, 1.035, e);
        c.tilt = lerp(c.tilt, 9.0, e);
        c.arm[0] = {lerp(c.arm[0].upper, -26.0, e), lerp(c.arm[0].lower, -78.0, e), lerp(0.0, -24.0, e), e > 0.4 ? Grasp::open : Grasp::relaxed};
        c.arm[1] = {lerp(c.arm[1].upper, 26.0, e), lerp(c.arm[1].lower, 78.0, e), lerp(0.0, 24.0, e), e > 0.4 ? Grasp::open : Grasp::relaxed};
    }

    void jump_all(Controls& c, double p) const {
        const double air = std::clamp((p - kTakeOff) / (kLanding - kTakeOff), 0.0, 1.0);
        const double off = air > 0.0 && air < 1.0 ? math::sin(math::kPi * air) : 0.0;
        const double crouch = p < kTakeOff ? math::sin(math::kPi * 0.5 * smooth(p / kTakeOff)) * smooth((kTakeOff - p) / (0.3 * kTakeOff))
                              : p > kLanding ? smooth((p - kLanding) / 0.08) * smooth((1.0 - p) / 0.16)
                                             : 0.0;
        if (!rig_.walks()) {
            c.stretch = 1.0 - 0.16 * crouch + 0.1 * off;
            return;
        }
        c.pelvis = {-8.0 * crouch, 1.0 + 55.0 * crouch};
        c.lean = 16.0 * crouch - 3.0 * off;
        for (int foot = 0; foot < 2; ++foot) {
            c.foot[foot].y = -34.0 * off * (foot == 0 ? 1.0 : 0.6);
            c.pitch[foot] = 26.0 * off;
        }
    }

    // ---- Aiming ----

    // The target in the character's own space, or nothing if there is nowhere to aim.
    std::optional<Vec2> aim(const AimTarget& target) const {
        switch (target.kind) {
            case AimTarget::Kind::point: return to_figure_.map(target.point);
            case AimTarget::Kind::node: return to_figure_.map(stage_.point_of(target.node, target.place, time_));
            default: return std::nullopt;
        }
    }
    Vec2 aim_or_ahead(const AimTarget& target) const { return aim(target).value_or(Vec2{900.0, rig_.rest_of("head").y}); }

    void look(Controls& c, const RigAction& action) const {
        if (action.at.kind == AimTarget::Kind::viewer) {
            c.look = {0.0, 0.0};
            c.tilt = 0.0;
            c.turn = 0.0;
            return;
        }
        const Vec2 way = aim_or_ahead(action.at) - rig_.rest_of("face");
        const double distance = std::max(length(way), 1.0);
        const double strength = std::min(1.0, distance / 160.0);
        c.look = {way.x / distance * strength, way.y / distance * strength};
        c.turn = std::clamp(0.7 * c.look.x, -0.6, 0.6);  // Farther, and the face would slide off the head.
        c.tilt = 11.0 * c.look.y * (c.look.x >= 0.0 ? 1.0 : -1.0);
    }

    // The pelvis and the leaning body, in the character's space.
    Affine pelvis_matrix() const {
        const RigPart& pelvis = rig_.parts[static_cast<std::size_t>(rig_.pelvis)];
        if (rig_.pelvis == rig_.body) return place(pelvis.position + now_.pelvis, now_.lean, {2.0 - now_.stretch, now_.stretch});
        return place(pelvis.position + now_.pelvis, 0.0);
    }
    Affine body_matrix() const {
        if (rig_.pelvis == rig_.body) return pelvis_matrix();
        return pelvis_matrix() * place(rig_.parts[static_cast<std::size_t>(rig_.body)].position, now_.lean, {2.0 - now_.stretch, now_.stretch});
    }

    // Puts a hand at a point of the body's space.
    Arm hand_at(int arm, Vec2 target, double bend) const {
        const RigChain& chain = rig_.arms[static_cast<std::size_t>(arm)];
        const TwoBones bones = reach(chain.upper_length, chain.lower_length, bend * chain.bend, target - rig_.parts[static_cast<std::size_t>(chain.upper)].position);
        return {bones.upper, bones.lower, 0.0, Grasp::relaxed};
    }

    void point_arm(Controls& c, const RigAction& action, double t) const {
        const RigChain& chain = rig_.arms[static_cast<std::size_t>(action.limb)];
        const Vec2 shoulder = rig_.parts[static_cast<std::size_t>(chain.upper)].position;
        const Vec2 way = body_matrix().inverse().map(aim_or_ahead(action.at)) - shoulder;
        const double distance = std::max(length(way), 1.0);
        // A short push now and then keeps a long point alive.
        const double full = (chain.upper_length + chain.lower_length) * (0.95 + 0.04 * wave(t / 0.9));
        const double span = std::min(std::max(distance - 40.0, 40.0), full) / distance;
        Arm& arm = c.arm[action.limb];
        arm = hand_at(action.limb, {shoulder.x + way.x * span, shoulder.y + way.y * span}, 1.0);
        arm.grasp = Grasp::point;
    }

    void wave_arm(Controls& c, int limb, double t) const {
        const double out = limb == 0 ? -1.0 : 1.0;  // Away from the body.
        c.arm[limb] = {out * 128.0, out * (44.0 + 24.0 * wave(t / 0.55)), out * 14.0 * wave(t / 0.55 - 0.15), Grasp::open};
    }

    void think_arm(Controls& c, const RigAction& action, double t) const {
        const Vec2 head = rig_.parts[static_cast<std::size_t>(rig_.head)].position;
        c.arm[action.limb] = hand_at(action.limb, {head.x + 8.0, head.y + 44.0 + 2.0 * wave(t / 1.6)}, 1.0);
        c.arm[action.limb].hand = 18.0;  // The chin rests on the fist.
        c.arm[action.limb].grasp = Grasp::fist;
        c.tilt = -7.0 + 1.5 * wave(t / 2.6);
        c.turn = 0.5;
    }

    // The beat now, and how far the move to its pose has come.
    static std::pair<std::int64_t, double> beat(const RigAction& action, Ticks time) {
        const auto after = std::upper_bound(action.beats.begin(), action.beats.end(), time);
        if (after == action.beats.begin()) return {-1, 1.0};
        return {after - action.beats.begin() - 1, smooth(static_cast<double>(time - *std::prev(after)) / static_cast<double>(ticks_from_ms(300)))};
    }
    double beat_noise(const RigAction& action, const char* stream, std::int64_t index) const { return noise(plan_.seed, action.id, stream, static_cast<std::uint64_t>(index + 1)); }

    void gesture_arms(Controls& c, const RigAction& action) const {
        const auto [index, move] = beat(action, std::min(time_, action.end));
        for (int arm = 0; arm < 2; ++arm) {
            if (action.limb != 2 && action.limb != arm) continue;
            const char* stream = arm == 0 ? "left" : "right";
            const auto pose = [&, i = index](std::int64_t offset) {
                const double high = beat_noise(action, stream, i + offset);
                const double accent = (i + offset + arm) % 2 == 0 ? 1.0 : 0.45;
                const double size = accent * (0.45 + 0.9 * action.amount);
                // An open hand on the strong beats, and sometimes a finger that makes the point.
                const Grasp grasp = action.grasp ? *action.grasp : accent < 1.0 ? Grasp::relaxed : beat_noise(action, arm == 0 ? "point_left" : "point_right", i + offset) > 0.72 ? Grasp::point : Grasp::open;
                // The near arm keeps its elbow at his side. Any farther forward, and it would lie across his chest.
                if (arm == 1) return Arm{12.0 - 20.0 * size * (0.4 + high), -74.0 - 34.0 * size * high, -18.0 * size, grasp};
                return Arm{-14.0 - 34.0 * size * (0.4 + high), -58.0 - 42.0 * size * high, -18.0 * size, grasp};
            };
            const Arm a = pose(-1);
            const Arm b = pose(0);
            c.arm[arm] = swing(a, b, move);
        }
    }

    void react_person(Controls& c, const RigAction& action, double p, double t) const {
        const double e = swell(p, 0.23, 0.27);
        const auto arms = [&](Arm left, Arm right) {
            const Arm wanted[] = {left, right};
            for (int i = 0; i < 2; ++i) c.arm[i] = swing(c.arm[i], wanted[i], e);
        };
        switch (action.reaction) {
            case RigAction::Reaction::surprised:
                c.lean = -11.0 * e;
                c.stretch = 1.0 + 0.045 * e;
                c.tilt = -7.0 * e;
                arms({-62.0, -88.0, -12.0, Grasp::open}, {62.0, 88.0, 12.0, Grasp::open});
                break;
            case RigAction::Reaction::annoyed:
                c.lean = 4.0 * e;
                c.tilt = (6.0 + 5.0 * wave(t / 0.5)) * e;
                c.turn = lerp(c.turn, 0.3 + 0.45 * wave(t / 0.5), e);
                arms({-54.0, 88.0, 0.0, Grasp::fist}, {54.0, -88.0, 0.0, Grasp::fist});  // Hands on the hips.
                break;
            case RigAction::Reaction::delighted: {
                const double hop = std::fabs(wave(t / 0.9));
                c.pelvis.y += 22.0 * hop * e;
                c.stretch = 1.0 + 0.03 * (1.0 - hop) * e;
                c.tilt = -6.0 * e;
                arms({-138.0, -22.0 - 16.0 * hop, -14.0 * hop, Grasp::open}, {138.0, 22.0 + 16.0 * hop, 14.0 * hop, Grasp::open});
                break;
            }
            case RigAction::Reaction::confused: {
                const Vec2 head = rig_.parts[static_cast<std::size_t>(rig_.head)].position;
                Arm scratch = hand_at(1, {head.x - 104.0 + 4.0 * wave(t / 0.35), head.y - 74.0}, -1.0);
                scratch.hand = 22.0 + 10.0 * wave(t / 0.35);
                scratch.grasp = Grasp::point;
                c.lean = -3.0 * e;
                c.tilt = 11.0 * e;
                arms({-30.0, -70.0, -24.0, Grasp::open}, scratch);
                break;
            }
        }
    }

    // ---- Tentacles ----

    // Starts at an angle and turns by the same amount at every joint. Written for the right side; the left
    // side mirrors it.
    static Tentacle arc(bool left, double start, double turn, double stretch = 1.0) {
        Tentacle out;
        for (std::size_t k = 0; k < 5; ++k) {
            const double angle = start + turn * static_cast<double>(k);
            out.angle[k] = left ? 180.0 - angle : angle;
        }
        out.stretch = stretch;
        out.sway = 0.45;
        return out;
    }
    static Tentacle mix_tentacles(Tentacle a, const Tentacle& b, double p) {
        for (std::size_t k = 0; k < 5; ++k) a.angle[k] = lerp(a.angle[k], b.angle[k], p);
        a.stretch = lerp(a.stretch, b.stretch, p);
        a.sway = lerp(a.sway, b.sway, p);
        return a;
    }

    void point_tentacle(Controls& c, const RigAction& action, double t) const {
        const auto index = static_cast<std::size_t>(action.limb);
        const RigTentacle& tentacle = rig_.tentacles[index];
        const Vec2 target = body_matrix().inverse().map(aim_or_ahead(action.at));
        Tentacle out = rest_tentacle(index);
        const double first = out.angle[0];
        out.stretch = 1.3 + 0.05 * wave(t / 0.9);
        out.sway = 0.25;
        // It leaves the body the way it always does, then bends towards the target. Where it has finished
        // bending decides the direction, so two rounds are enough.
        Vec2 from = tentacle.root;
        for (int round = 0; round < 2; ++round) {
            const Vec2 way = target - from;
            const double turn = short_turn(degrees(math::atan2(way.y, way.x)) - first);
            constexpr double share[] = {0.4, 0.85, 1.0, 1.0, 1.0};
            for (std::size_t k = 0; k < 5; ++k) out.angle[k] = first + turn * share[k];
            const std::vector<Vec2> points = shape(index, out);
            from = tentacle.root + points[2];
        }
        c.tentacle[index] = out;
    }

    void wave_tentacle(Controls& c, std::size_t index, double t) const {
        Tentacle out = arc(index < 4, 4.0, -19.0, 1.12);
        for (std::size_t k = 0; k < 5; ++k) out.angle[k] += 9.0 * static_cast<double>(k + 1) * wave(t / 0.6 - 0.12 * static_cast<double>(k));
        c.tentacle[index] = out;
    }

    void think_tentacle(Controls& c, const RigAction& action, double t) const {
        const auto index = static_cast<std::size_t>(action.limb);
        c.tentacle[index] = arc(index < 4, 18.0, -44.0 + 4.0 * wave(t / 1.3), 1.05);
        c.lean = 6.0 + 1.5 * wave(t / 2.8);
        c.stretch = 1.0;
    }

    void explain_all(Controls& c, const RigAction& action) const {
        const auto [index, move] = beat(action, std::min(time_, action.end));
        const double energy = 0.35 + action.amount;
        const auto side = [](std::int64_t i) { return i % 2 == 0 ? 1.0 : -1.0; };
        c.lean = lerp(side(index - 1), side(index), move) * 4.0 * energy;
        c.stretch = 1.0 + 0.045 * energy * math::sin(math::kPi * move);
        for (const std::size_t limb : {std::size_t{0}, std::size_t{1}, std::size_t{6}, std::size_t{7}}) {
            const bool left = limb < 4;
            const bool outer = limb == 0 || limb == 7;
            const std::string stream = "tentacle_" + std::to_string(limb + 1);
            const auto pose = [&, i = index](std::int64_t offset) {
                const std::int64_t at = i + offset;
                const double lift = (side(at) > 0.0) != left ? 1.0 : 0.3;
                const double high = beat_noise(action, stream.c_str(), at);
                return arc(left, (outer ? 24.0 : 52.0) - 38.0 * lift * energy * (0.5 + 0.5 * high), -9.0 - 13.0 * high * energy, 1.0 + 0.12 * lift);
            };
            c.tentacle[limb] = mix_tentacles(pose(-1), pose(0), move);
        }
    }

    void react_octopus(Controls& c, const RigAction& action, double p, double t) const {
        const double e = swell(p, 0.23, 0.27);
        const auto limbs = [&](const auto& make) {
            for (std::size_t limb = 2; limb < 6; ++limb) c.tentacle[limb] = mix_tentacles(c.tentacle[limb], make(limb), e);
        };
        const auto spread = [](std::size_t limb) { return limb == 2 || limb == 5 ? 40.0 : 66.0; };
        switch (action.reaction) {
            case RigAction::Reaction::surprised:
                c.stretch = 1.0 + 0.15 * e;
                limbs([&](std::size_t limb) { return arc(limb < 4, spread(limb), 0.0, 1.15); });
                break;
            case RigAction::Reaction::annoyed:
                c.stretch = 1.0 - 0.09 * e;
                c.lean = 5.0 * wave(t / 0.28) * e;
                limbs([&](std::size_t limb) { return arc(limb < 4, spread(limb) + 6.0 * wave(t / 0.28), -52.0, 0.95); });
                break;
            case RigAction::Reaction::delighted:
                c.stretch = 1.0 + 0.08 * wave(t / 0.42) * e;
                limbs([&](std::size_t limb) { return arc(limb < 4, spread(limb) + 16.0 * wave(t / 0.42 + 0.25 * static_cast<double>(limb)), -7.0, 1.05); });
                break;
            case RigAction::Reaction::confused:
                c.lean = 14.0 * e;
                limbs([&](std::size_t limb) { return arc(limb < 4, spread(limb) + 14.0, limb % 2 == 0 ? -46.0 : 6.0, 1.0); });
                break;
        }
    }

    // The six points of a tentacle, from its root.
    std::vector<Vec2> shape(std::size_t index, const Tentacle& tentacle) const {
        const std::vector<Vec2>& rest = rig_.tentacles[index].points;
        std::vector<Vec2> out = {rest[0]};
        for (std::size_t k = 0; k < 5; ++k) {
            const double size = length(rest[k + 1] - rest[k]) * tentacle.stretch;
            const math::SinCos way = math::sincos_degrees(tentacle.angle[k]);
            out.push_back({out.back().x + size * way.cos, out.back().y + size * way.sin});
        }
        return out;
    }

    // ---- Follow-through ----

    // How far point k of a tentacle lags behind the body, in the character's space. This is the response of a
    // damped spring to the last moments of the body's path, so no earlier frame is needed.
    std::array<Vec2, 6> lags() const {
        static const std::array<std::array<double, kLagSamples>, 6> weights = [] {
            constexpr double damping = 0.45;
            constexpr double speed = kTau * 2.2;
            const double ringing = speed * std::sqrt(1.0 - damping * damping);
            std::array<std::array<double, kLagSamples>, 6> out{};
            for (std::size_t k = 0; k < 6; ++k) {
                double total = 0.0;
                for (std::size_t i = 0; i < kLagSamples; ++i) {
                    const double t = 0.001 * (static_cast<double>(kLagStepMs) * static_cast<double>(i) - 30.0 * static_cast<double>(k));
                    out[k][i] = t > 0.0 ? math::exp(-damping * speed * t) * math::sin(ringing * t) : 0.0;
                    total += out[k][i];
                }
                for (double& each : out[k]) each /= total;
            }
            return out;
        }();
        const auto where = [&](Ticks time) {
            const Ticks t = std::max<Ticks>(time, 0);
            const Vec2 root = root_at(t);
            return stage_.world_of(node_, t).map({root.x * side_, root.y});
        };
        const Vec2 here = where(time_);
        std::array<Vec2, 6> out{};
        for (std::size_t i = 1; i < kLagSamples; ++i) {
            const Vec2 moved = to_figure_.map_vector(where(time_ - ticks_from_ms(kLagStepMs * static_cast<std::int64_t>(i))) - here);
            // The root of a limb stays on the body, so the lag grows along it.
            for (std::size_t k = 1; k < 6; ++k) {
                const double share = weights[k][i] * static_cast<double>(k) / 5.0;
                out[k] = {out[k].x + moved.x * share, out[k].y + moved.y * share};
            }
        }
        for (Vec2& each : out) {
            // Bends towards a limit instead of stretching without end.
            const double size = length(each);
            const double kept = kLongestLag / (kLongestLag + size);
            each = {each.x * kept, each.y * kept};
        }
        return out;
    }

    // ---- Putting it together ----

    void place_parts(CharacterPose& out, const std::array<Vec2, 6>& lag) const {
        const std::size_t count = rig_.parts.size();
        std::vector<double> turned(count, 0.0);
        out.scales.assign(count, 1.0);
        const auto set = [&](int part, double value) {
            if (part >= 0) turned[static_cast<std::size_t>(part)] = value;
        };
        const auto grow = [&](const char* part, double value) {
            if (const int found = rig_.find_part(part); found >= 0) out.scales[static_cast<std::size_t>(found)] = value;
        };
        set(rig_.head, now_.tilt - 0.35 * now_.lean);  // The head stays more upright than the body.
        if (rig_.walks()) {
            for (std::size_t i = 0; i < 2; ++i) {
                const Arm& arm = now_.arm[i];
                set(rig_.arms[i].upper, arm.upper);
                set(rig_.arms[i].lower, arm.lower);
                set(rig_.arms[i].end, arm.hand);
                const RigChain& leg = rig_.legs[i];
                const Vec2 hip = pelvis_matrix().map(rig_.parts[static_cast<std::size_t>(leg.upper)].position);
                const TwoBones bones = reach(leg.upper_length, leg.lower_length, leg.bend, {now_.foot[i].x - hip.x, now_.foot[i].y - rig_.ankle - hip.y});
                set(leg.upper, bones.upper);
                set(leg.lower, bones.lower);
                set(leg.end, now_.pitch[i] - bones.upper - bones.lower);
            }
            grow("stool", now_.stool);
        }
        for (std::size_t i = 0; i < count; ++i)
            if (rig_.parts[i].while_free) out.scales[i] = 1.0 - busy(rig_.parts[i].while_free);
        for (const PartTrack& direct : plan_.parts) apply_direct(direct, turned[static_cast<std::size_t>(direct.part)]);
        for (std::size_t i = 0; i < 2 && !rig_.hands.empty(); ++i) {
            const RigChain& arm = rig_.arms[i];
            const double lower = turned[static_cast<std::size_t>(arm.lower)];
            out.hands[i].grasp = now_.arm[i].grasp;
            // The thumb stays on top, or towards the head, when the hand points backwards.
            out.hands[i].mirrored = turned[static_cast<std::size_t>(arm.upper)] + lower > 20.0;
            // He turns a little away, so his body is in front of the left shoulder, unless the forearm folds over it.
            if (i == 0) out.far_arm_behind = lower < 45.0;
        }
        for (std::size_t i = 0; i < count; ++i)  // Something held needs fingers around it.
            for (std::size_t arm = 0; arm < 2 && !rig_.hands.empty(); ++arm)
                if (rig_.parts[i].while_free && out.scales[i] > 0.4 && out.hands[arm].grasp == Grasp::relaxed && rig_.has_part_below(static_cast<int>(i), rig_.arms[arm].end)) out.hands[arm].grasp = Grasp::fist;

        for (std::size_t i = 0; i < count; ++i) {
            const RigPart& part = rig_.parts[i];
            const double follow = std::clamp(-lag[2].x * part.follow / 100.0, -40.0, 40.0);
            const double angle = std::clamp(turned[i], part.lowest, part.highest) + follow;
            const double grown = out.scales[i];
            Affine local;
            if (static_cast<int>(i) == rig_.pelvis) local = pelvis_matrix();
            else if (static_cast<int>(i) == rig_.body) local = pelvis_matrix().inverse() * body_matrix();
            else local = place(part.position, angle, {std::max(grown, 0.01), std::max(grown, 0.01)});
            if (part.tentacle >= 0 && part.parent < 0) {
                if (out.tentacles.empty()) place_tentacles(out, lag);
                local = tip_matrix(out, static_cast<std::size_t>(part.tentacle)) * local;
            }
            if ((static_cast<int>(i) == rig_.pelvis || static_cast<int>(i) == rig_.body) && angle != 0.0) local = local * place({}, angle);
            out.parts.push_back(part.parent < 0 ? local : out.parts[static_cast<std::size_t>(part.parent)] * local);
        }
    }

    // Where something held by a tentacle is. It stays upright and only tilts a little as the tip turns.
    Affine tip_matrix(const CharacterPose& pose, std::size_t index) const {
        const auto way = [](const std::vector<Vec2>& points) {
            const Vec2 end = points[5] - points[3];
            return math::atan2(end.y, end.x);
        };
        const std::vector<Vec2>& points = pose.tentacles[index];
        const double tilt = 28.0 * math::sin(way(points) - way(rig_.tentacles[index].points));
        return place(points[5], tilt, {index < 4 ? -1.0 : 1.0, 1.0});
    }

    // How far any action other than walking has taken over one of the channels.
    double busy(channel::Mask mask) const {
        using enum RigAction::Kind;
        double out = 0.0;
        for (const RigAction& action : plan_.actions) {
            if (action.start > time_) break;
            const bool walking = action.kind == walk || action.kind == run || action.kind == walk_to || action.kind == run_to;
            if (!walking && ((action.claimed | action.spare) & mask)) out = std::max(out, weight(action, time_));
        }
        return out;
    }

    // A direct clip takes the joint over while it runs and gives it back afterwards. A "set" keeps it.
    void apply_direct(const PartTrack& direct, double& angle) const {
        const std::vector<Segment>& segments = direct.track.segments;
        const auto after = std::upper_bound(segments.begin(), segments.end(), time_, [](Ticks t, const Segment& s) { return t < s.start; });
        if (after == segments.begin()) return;
        const auto current = std::prev(after);
        const double fade = static_cast<double>(ticks_from_ms(kReleaseMs));
        const auto held = [&](const Segment& s, Ticks time) {
            return time <= s.end || s.start == s.end ? 1.0 : 1.0 - smooth(static_cast<double>(time - s.end) / fade);
        };
        // Back through segments that touch, to where the clip took over.
        auto first = current;
        while (first != segments.begin() && held(*std::prev(first), first->start) > 0.0) --first;
        const double taken = first->start == 0 ? 1.0 : smooth(static_cast<double>(time_ - first->start) / fade);
        angle = lerp(angle, std::get<double>(*direct.track.at(time_)), taken * held(*current, time_));
    }

    void place_tentacles(CharacterPose& out, const std::array<Vec2, 6>& lag) const {
        const Affine& body = out.parts[static_cast<std::size_t>(rig_.body)];
        for (std::size_t i = 0; i < rig_.tentacles.size(); ++i) {
            const Vec2 root = data_.tentacle_root[i].value_or(rig_.tentacles[i].root);
            const bool direct = data_.tentacle_points[i].has_value();
            std::vector<Vec2> points = direct ? *data_.tentacle_points[i] : shape(i, now_.tentacle[i]);
            const std::string stream = "tentacle_" + std::to_string(i + 1);
            const double period = 2.6 * (0.85 + 0.3 * random(stream.c_str()));
            const double amplitude = 14.0 * (direct ? 0.5 : now_.tentacle[i].sway) * (plan_.idle ? 1.0 : 0.0);
            const std::vector<Vec2> still = points;
            for (std::size_t k = 0; k < points.size(); ++k) {
                const Vec2 along = still[std::min(k + 1, points.size() - 1)] - still[k == 0 ? 0 : k - 1];
                const double size = std::max(length(along), 1.0e-6);
                const double u = static_cast<double>(k) / 5.0;
                const double sway = amplitude * u * std::sqrt(u) * math::sin(kTau * (seconds(time_) / period + rig_.tentacles[i].phase) - 0.9 * static_cast<double>(k));
                points[k] = {points[k].x - along.y / size * sway, points[k].y + along.x / size * sway};
                points[k] = body.map(root + points[k]) + lag[std::min<std::size_t>(k, 5)];
            }
            out.tentacles.push_back(std::move(points));
        }
    }

    // ---- Face ----

    double loudness(const RigAction& action) const {
        if (action.loudness.empty()) return 0.75;  // A silent stand-in.
        const double at = static_cast<double>(time_ - action.line_start) / static_cast<double>(ticks_from_ms(kLoudnessWindowMs)) - 0.5;
        const auto level = [&](double index) { return action.loudness[static_cast<std::size_t>(std::clamp(index, 0.0, static_cast<double>(action.loudness.size() - 1)))]; };
        const double before = std::floor(at);
        return lerp(level(before), level(before + 1.0), at - before);
    }

    // The average over 60 ms, which rounds the corners between shapes without delaying them.
    MouthShape speaking(const RigAction& action, const MouthShape& pause) const {
        const Ticks half = ticks_from_ms(30);
        const Ticks from = time_ - half;
        MouthShape out;
        out.width = 0.0;
        double total = 0.0;
        const auto add = [&](const MouthShape& shape, double share) {
            total += share;
            out = {out.width + shape.width * share, out.open + shape.open * share,     out.curve + shape.curve * share,
                   out.teeth + shape.teeth * share, out.tongue + shape.tongue * share, out.skew + shape.skew * share};
        };
        const auto first = std::partition_point(action.mouths.begin(), action.mouths.end(), [&](const TimedMouth& m) { return m.end <= from; });
        for (auto each = first; each != action.mouths.end() && each->start < time_ + half; ++each)
            add(each->shape, static_cast<double>(std::min(each->end, time_ + half) - std::max(each->start, from)) / static_cast<double>(2 * half));
        out.open *= 0.4 + 0.6 * std::sqrt(loudness(action));
        add(pause, std::max(0.0, 1.0 - total));
        return out;
    }

    double blink(Ticks time) const {
        if (!plan_.idle || time < 0) return 1.0;
        const std::int64_t slot = time / ticks_from_ms(4000);
        const auto index = static_cast<std::uint64_t>(slot);
        const double into = static_cast<double>(time - slot * ticks_from_ms(4000)) / static_cast<double>(kTicksPerMs);
        const auto closed = [&](double start) {
            const double p = (into - start) / 140.0;
            return p > 0.0 && p < 1.0 ? std::min(1.0, 1.25 * math::sin(math::kPi * p)) : 0.0;
        };
        const double start = 200.0 + 3200.0 * random("blink", index);
        double shut = closed(start);
        if (random("blink_again", index) < 1.0 / 6.0) shut = std::max(shut, closed(start + 230.0));
        return 1.0 - shut;
    }

    FacePose face() const {
        FacePose out = plan_.faces.front().face;
        for (std::size_t i = 1; i < plan_.faces.size(); ++i) {
            const FaceChange& change = plan_.faces[i];
            if (change.start > time_) break;
            out = mix(out, change.face, change.end > change.start ? smooth(static_cast<double>(time_ - change.start) / static_cast<double>(change.end - change.start)) : 1.0);
        }
        out = mix(rig_.expressions.at("neutral"), out, data_.intensity);
        for (const RigAction& action : plan_.actions) {
            if (action.start > time_) break;
            const double share = action.kind == RigAction::Kind::talk ? weight(action, time_) : 0.0;
            if (!(share > 0.0)) continue;
            MouthShape rest = out.mouth;
            rest.open = std::min(rest.open, 0.1);
            MouthShape speech = speaking(action, rest);
            speech.curve += 0.45 * out.mouth.curve;  // The mood still shows while speaking.
            speech.skew += 0.4 * out.mouth.skew;
            out.mouth = mix(out.mouth, speech, share);
        }
        if (data_.eye_shape) out.eye = eye_shape(*data_.eye_shape);
        if (data_.eye_open) out.eye_open = *data_.eye_open;
        if (data_.mouth_shape) out.mouth = mouth_shape(*data_.mouth_shape);
        if (data_.mouth_open) out.mouth.open = *data_.mouth_open;
        out.startled = smooth((out.eye_open - 1.2) / 0.2);
        if (rig_.face.blink_apart > 0.0) out.right_open = out.eye_open * blink(time_ - ticks_from_ms(static_cast<std::int64_t>(rig_.face.blink_apart)));
        out.eye_open *= blink(time_);
        return out;
    }

    static constexpr auto wave_kind = RigAction::Kind::wave;  // wave() is also a function here.

    const Stage& stage_;
    std::size_t node_;
    const CharacterData& data_;
    const Rig& rig_;
    const CharacterPlan& plan_;
    Ticks time_;
    double side_ = 1.0;
    Affine to_figure_;
    Controls now_;
};

// Grey artwork through the mood: black is the shade, middle grey the base, white the light colour.
Color recolored(Color grey, const MoodColors& mood) {
    const double tone = static_cast<double>((grey.argb >> 8) & 0xFFu) / 255.0;
    const Color a = tone < 0.5 ? mood.shade : mood.base;
    const Color b = tone < 0.5 ? mood.base : mood.light;
    const double p = tone < 0.5 ? tone * 2.0 : tone * 2.0 - 1.0;
    std::uint32_t out = grey.argb & 0xFF000000u;
    for (const int shift : {16, 8, 0})
        out |= static_cast<std::uint32_t>(lerp(static_cast<double>((a.argb >> shift) & 0xFFu), static_cast<double>((b.argb >> shift) & 0xFFu), p) + 0.5) << shift;
    return {out};
}

// `from` above 0 draws only the end, once more over something that it holds.
void draw_tentacle(const RigTentacle& tentacle, const std::vector<Vec2>& points, bool left, const MoodColors& mood, const Ink& ink, std::vector<PlacedShape>& out, std::size_t from = 0) {
    constexpr int samples = 24;
    const std::vector<Vec2> line = smooth_curve(points, samples);
    std::vector<Vec2> sides[2];
    std::vector<Vec2> normals;
    const auto width = [&](std::size_t i) { return lerp(tentacle.width_root, tentacle.width_tip, static_cast<double>(i) / (samples - 1)) / 2.0; };
    for (std::size_t i = 0; i < line.size(); ++i) {
        const Vec2 along = line[std::min(i + 1, line.size() - 1)] - line[i == 0 ? 0 : i - 1];
        const double size = std::max(length(along), 1.0e-6);
        const Vec2 normal{-along.y / size, along.x / size};
        normals.push_back(normal);
        if (i < from) continue;
        sides[0].push_back({line[i].x + normal.x * width(i), line[i].y + normal.y * width(i)});
        sides[1].push_back({line[i].x - normal.x * width(i), line[i].y - normal.y * width(i)});
    }
    // Both ends are round: half a circle from one side to the other.
    std::vector<Vec2> outline = sides[0];
    const auto cap = [&](std::size_t at, double side) {
        const Vec2 across{normals[at].x * side * width(at), normals[at].y * side * width(at)};
        for (int i = 1; i < 10; ++i) {
            const math::SinCos turn = math::sincos(math::kPi * i / 10.0);
            outline.push_back({line[at].x + across.x * turn.cos + across.y * turn.sin, line[at].y + across.y * turn.cos - across.x * turn.sin});
        }
    };
    cap(line.size() - 1, 1.0);
    outline.insert(outline.end(), sides[1].rbegin(), sides[1].rend());
    if (from == 0) cap(0, -1.0);

    ShapeData limb;
    limb.kind = ShapeData::Kind::polyline;
    limb.points = std::move(outline);
    limb.fill = recolored(Color{tentacle.z < -1 ? 0xFF454545u : 0xFF747474u}, mood);
    if (ink.outline > 0.0) {
        // The end alone has no line across, so that it goes on from the rest.
        if (from == 0) limb.points.push_back(limb.points.front());
        limb.stroke = ink.color;
        limb.stroke_width = ink.outline;
    }
    out.push_back({std::move(limb), {}});
    // Suckers on the side that curls inwards, and hatching on the other. Its lines belong to places along the
    // limb, so they bend with it.
    const double inside = left ? 1.0 : -1.0;
    if (ink.spacing > 0.0) {
        ShapeData hatch;
        hatch.kind = ShapeData::Kind::path;
        hatch.stroke = ink.hatch;
        hatch.stroke_width = ink.width;
        const auto edge = [&](std::size_t i, double share) { return Vec2{line[i].x + normals[i].x * inside * width(i) * share, line[i].y + normals[i].y * inside * width(i) * share}; };
        for (std::size_t i = std::max<std::size_t>(from, 1); i + 2 < line.size(); ++i) {
            const Vec2 a = edge(i, 0.95);
            const Vec2 b = edge(i + 1, 0.42);
            hatch.path.push_back({'M', {a.x, a.y}});
            hatch.path.push_back({'L', {b.x, b.y}});
        }
        out.push_back({std::move(hatch), {}});
    }
    for (std::size_t i = 7; i < line.size(); i += 3) {
        if (i < from) continue;
        ShapeData sucker;
        sucker.kind = ShapeData::Kind::ellipse;
        const double size = width(i) * 0.62;
        sucker.size = {size, size};
        sucker.fill = recolored(Color{tentacle.z < -1 ? 0xFF8C8C8Cu : 0xFFC4C4C4u}, mood);
        const double offset = -inside * width(i) * 0.42;
        out.push_back({std::move(sucker), place({line[i].x + normals[i].x * offset, line[i].y + normals[i].y * offset}, 0.0)});
    }
}

// A piece of an arm: a round stroke along the shoulder, the elbow and the wrist, drawn as its line first and its
// colour over it. The elbow is a curve, and the ink begins a little after the start, so that a sleeve grows out
// of the body and a forearm out of its upper arm.
struct Limb {
    Vec2 joints[3];
    double width[3];
    Color fill;
    double from = 0.0;  // Share of the way: 0 the shoulder, 0.5 the elbow, 1 the wrist.
    double to = 1.0;
    double plain = 6.0;  // So far from the start there is no line, and after `fade` more all of it.
    double fade = 20.0;   // 0: the line goes around the start.
    bool cuff = false;
    bool open = false;  // No line across the end, because something goes on from it.
};

void draw_limb(const Limb& limb, const Ink& ink, std::vector<PlacedShape>& out) {
    constexpr int kSteps = 40;
    constexpr double kCut = 36.0;  // Of each bone goes into the curve of the elbow.
    const Vec2 upper = limb.joints[1] - limb.joints[0];
    const Vec2 lower = limb.joints[2] - limb.joints[1];
    const double lengths[2] = {std::max(length(upper), 1.0), std::max(length(lower), 1.0)};
    const auto at = [&](double share) {
        const double along = share < 0.5 ? (share * 2.0 - 1.0) * lengths[0] : (share * 2.0 - 1.0) * lengths[1];  // From the elbow.
        if (along <= -kCut) return lerp(limb.joints[1], limb.joints[0], -along / lengths[0]);
        if (along >= kCut) return lerp(limb.joints[1], limb.joints[2], along / lengths[1]);
        const double t = (along + kCut) / (2.0 * kCut);
        const Vec2 a = lerp(limb.joints[1], limb.joints[0], kCut / lengths[0]);
        const Vec2 b = lerp(limb.joints[1], limb.joints[2], kCut / lengths[1]);
        return lerp(lerp(a, limb.joints[1], t), lerp(limb.joints[1], b, t), t);
    };
    std::vector<Vec2> line;
    std::vector<Vec2> normals;
    std::vector<double> half;
    std::vector<double> gone{0.0};  // Length so far.
    for (int i = 0; i <= kSteps; ++i) {
        const double share = lerp(limb.from, limb.to, static_cast<double>(i) / kSteps);
        line.push_back(at(share));
        half.push_back((share < 0.5 ? lerp(limb.width[0], limb.width[1], share * 2.0) : lerp(limb.width[1], limb.width[2], share * 2.0 - 1.0)) / 2.0);
        if (i > 0) gone.push_back(gone.back() + length(line.back() - line[line.size() - 2]));
    }
    for (std::size_t i = 0; i < line.size(); ++i) {
        const Vec2 along = line[std::min(i + 1, line.size() - 1)] - line[i == 0 ? 0 : i - 1];
        const double size = std::max(length(along), 1.0e-6);
        normals.push_back({-along.y / size, along.x / size});
    }
    // Discs and the pieces between them, all turning the same way, so that together they are one shape.
    const auto tube = [&](const std::function<double(std::size_t)>& grown, Color fill) {
        ShapeData shape;
        shape.kind = ShapeData::Kind::path;
        shape.fill = fill;
        const auto add = [&](const std::vector<Vec2>& loop) {
            double area = 0.0;
            for (std::size_t i = 0; i < loop.size(); ++i) area += loop[i].x * loop[(i + 1) % loop.size()].y - loop[(i + 1) % loop.size()].x * loop[i].y;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const Vec2& p = loop[area < 0.0 ? loop.size() - 1 - i : i];
                shape.path.push_back({i == 0 ? 'M' : 'L', {p.x, p.y}});
            }
            shape.path.push_back({'Z', {}});
        };
        for (std::size_t i = 0; i < line.size(); ++i) {
            const double r = half[i] + grown(i);
            if (i + 1 < line.size()) {
                const double s = half[i + 1] + grown(i + 1);
                add({{line[i].x + normals[i].x * r, line[i].y + normals[i].y * r}, {line[i + 1].x + normals[i + 1].x * s, line[i + 1].y + normals[i + 1].y * s},
                     {line[i + 1].x - normals[i + 1].x * s, line[i + 1].y - normals[i + 1].y * s}, {line[i].x - normals[i].x * r, line[i].y - normals[i].y * r}});
            }
            // Round at the start and in the curve. The end is cut straight.
            if ((i > 0 && i % 4 != 0) || gone.back() - gone[i] < r) continue;
            std::vector<Vec2> disc;
            for (int k = 0; k < 28; ++k) {
                const math::SinCos turn = math::sincos(2.0 * math::kPi * k / 28.0);
                disc.push_back({line[i].x + r * turn.cos, line[i].y + r * turn.sin});
            }
            add(disc);
        }
        out.push_back({std::move(shape), {}});
    };
    const double edge = ink.outline / 2.0;
    if (ink.outline > 0.0) tube([&](std::size_t i) { return limb.fade > 0.0 ? lerp(-edge - 1.0, edge, smooth((gone[i] - limb.plain) / limb.fade)) : edge; }, ink.color);
    tube([&](std::size_t) { return -edge; }, limb.fill);
    const auto across = [&](std::size_t i, double share) { return Vec2{line[i].x + normals[i].x * half[i] * share, line[i].y + normals[i].y * half[i] * share}; };
    const auto lines = [&](Color color, double width, const std::function<void(ShapeData&)>& draw) {
        ShapeData shape;
        shape.kind = ShapeData::Kind::path;
        shape.stroke = color;
        shape.stroke_width = width;
        draw(shape);
        if (!shape.path.empty()) out.push_back({std::move(shape), {}});
    };
    const auto join = [](ShapeData& shape, Vec2 a, Vec2 b) {
        shape.path.push_back({'M', {a.x, a.y}});
        shape.path.push_back({'L', {b.x, b.y}});
    };
    if (ink.spacing > 0.0)  // Hatching on the side away from the light, which comes from above and behind him.
        lines(ink.hatch, ink.width, [&](ShapeData& shape) {
            double next = limb.fade > 0.0 ? limb.plain + 0.5 * limb.fade : 6.0;
            for (std::size_t i = 1; i + 2 < line.size(); ++i) {
                if (gone[i] < next || gone.back() - gone[i] < (limb.cuff ? 20.0 : 6.0)) continue;
                next = gone[i] + ink.spacing;
                const double side = normals[i].x + 0.6 * normals[i].y > 0.0 ? 1.0 : -1.0;
                join(shape, across(i, 0.9 * side), across(i + 2, 0.42 * side));
            }
        });
    if (ink.outline > 0.0) {
        const std::size_t last = line.size() - 1;
        if (limb.cuff) {
            std::size_t band = last;
            while (band > 0 && gone[last] - gone[band] < 13.0) --band;
            lines(ink.color, ink.outline * 0.7, [&](ShapeData& shape) { join(shape, across(band, 0.95), across(band, -0.95)); });
        }
        if (!limb.open) lines(ink.color, ink.outline, [&](ShapeData& shape) { join(shape, across(last, 1.0), across(last, -1.0)); });
    }
}

}  // namespace

TwoBones reach(double upper_length, double lower_length, double bend, Vec2 target) {
    const double farthest = (upper_length + lower_length) * 0.9995;
    const double nearest = std::fabs(upper_length - lower_length) + 1.0;
    const double real = length(target);
    if (!(real > 1.0e-6)) target = {0.0, nearest};
    const double distance = std::clamp(real, nearest, farthest);
    const double cosine = std::clamp((upper_length * upper_length + distance * distance - lower_length * lower_length) / (2.0 * upper_length * distance), -1.0, 1.0);
    const double inner = degrees(math::atan2(std::sqrt(1.0 - cosine * cosine), cosine));
    // Hanging down is (0, 1), and turning clockwise moves it towards -x.
    const double direct = degrees(math::atan2(-target.x, target.y));
    const double upper = direct + bend * inner;
    const math::SinCos u = math::sincos_degrees(upper);
    const math::SinCos d = math::sincos_degrees(direct);
    const Vec2 rest{-d.sin * distance + u.sin * upper_length, d.cos * distance - u.cos * upper_length};
    return {upper, short_turn(degrees(math::atan2(-rest.x, rest.y)) - upper)};
}

std::vector<Vec2> smooth_curve(const std::vector<Vec2>& points, int samples) {
    std::vector<Vec2> p = {{2.0 * points[0].x - points[1].x, 2.0 * points[0].y - points[1].y}};
    p.insert(p.end(), points.begin(), points.end());
    const Vec2 last = points.back();
    const Vec2 before = points[points.size() - 2];
    p.push_back({2.0 * last.x - before.x, 2.0 * last.y - before.y});

    std::vector<Vec2> out;
    const auto spans = static_cast<double>(points.size() - 1);
    for (int i = 0; i < samples; ++i) {
        const double at = spans * i / (samples - 1);
        const std::size_t span = std::min(static_cast<std::size_t>(at), points.size() - 2);
        const Vec2* v = &p[span];
        // Knots spaced by the square root of the distance avoid loops and cusps.
        double knot[4] = {};
        for (std::size_t k = 1; k < 4; ++k) knot[k] = knot[k - 1] + std::max(std::sqrt(length(v[k] - v[k - 1])), 1.0e-4);
        const double t = lerp(knot[1], knot[2], at - static_cast<double>(span));
        Vec2 a[4] = {v[0], v[1], v[2], v[3]};
        for (std::size_t level = 1; level < 4; ++level)
            for (std::size_t k = 0; k + level < 4; ++k) {
                // Barry and Goldman's pyramid: the middle level uses the inner knots at both ends.
                const std::size_t from = level == 3 ? 1 : k;
                const std::size_t to = level == 3 ? 2 : k + level;
                a[k] = lerp(a[k], a[k + 1], (t - knot[from]) / (knot[to] - knot[from]));
            }
        out.push_back(a[0]);
    }
    return out;
}

Affine CharacterPose::place(const Rig& rig, const std::string& name) const {
    const RigAnchor& anchor = rig.anchors.at(name.empty() ? "center" : name);
    const auto index = static_cast<std::size_t>(anchor.part);
    if (index < parts.size()) return figure * parts[index] * ae::place(anchor.position, 0.0);
    return figure * ae::place(tentacles[index - parts.size()].back(), 0.0);
}

CharacterPose pose_character(const Stage& stage, std::size_t node, const CharacterData& data, Ticks time) { return Poser(stage, node, data, time).pose(); }

namespace {

// Draws a part of an arm in the smooth way, if the rig has hands for it. Sleeves and skin are one limb each; the
// forearm of a sleeve goes over the hand, and a bare hand over its forearm.
bool draw_arm(const Rig& rig, const CharacterPose& pose, int index, std::vector<PlacedShape>& out) {
    if (rig.hands.empty()) return false;
    for (std::size_t side = 0; side < 2; ++side) {
        const RigChain& arm = rig.arms[side];
        const auto part = [&](int i) -> const RigPart& { return rig.parts[static_cast<std::size_t>(i)]; };
        const auto joint = [&](int i) { return pose.parts[static_cast<std::size_t>(i)].map({}); };
        const Color sleeve = *part(arm.upper).art->fill;
        const Color skin = *part(arm.end).art->fill;
        const bool dressed = sleeve.argb != skin.argb;
        // Only what has the colour of the body can grow out of it. The left arm comes from behind it.
        const RigPart& body = part(rig.body);
        const auto fading = [&](Color fill) { return side == 1 && body.art && body.art->fill && body.art->fill->argb == fill.argb ? 20.0 : 0.0; };
        Limb limb{{joint(arm.upper), joint(arm.lower), joint(arm.end)}, {part(arm.upper).art->size.x + 4.0, part(arm.lower).art->size.x + 2.0, part(arm.lower).art->size.x - (dressed ? 4.0 : 12.0)}, sleeve, 0.0, 1.0, 6.0, fading(sleeve), dressed};
        if (!rig.parts[static_cast<std::size_t>(index)].art) return false;
        if (part(index).sleeve > 0.0 && part(index).parent == arm.upper) {
            limb.to = part(index).sleeve / 2.0;
            limb.fill = *part(index).art->fill;
            limb.fade = fading(limb.fill);
            limb.width[0] = limb.width[1] = part(index).art->size.x;
            limb.cuff = true;
            draw_limb(limb, rig.ink, out);
            return true;
        }
        if (index == arm.upper) {
            limb.to = 0.56;
            limb.cuff = false;
            limb.open = true;
            draw_limb(limb, rig.ink, out);
            return true;
        }
        if (index == arm.lower) return true;
        if (index != arm.end) continue;
        limb.from = 0.5;
        limb.plain = 0.0;  // Out of the upper arm.
        limb.fade = 9.0;
        const auto hand = [&] {
            const CharacterPose::Hand& held = pose.hands[side];
            const HandArt& art = rig.hands[static_cast<std::size_t>(held.grasp)];
            const Affine at = pose.parts[static_cast<std::size_t>(arm.end)] * place({}, 0.0, {held.mirrored ? -1.0 : 1.0, 1.0});
            PlacedShape shape{art.shape, at};
            shape.shape.fill = skin;
            out.push_back(std::move(shape));
            out.push_back({art.lines, at});
        };
        if (dressed) hand();
        limb.open = !dressed;
        draw_limb(limb, rig.ink, out);
        if (!dressed) {
            hand();
            Ink none;  // Skin over the line between the two.
            none.outline = 0.0;
            none.spacing = 0.0;
            limb.from = 0.82;
            for (double& width : limb.width) width -= rig.ink.outline;
            draw_limb(limb, none, out);
        }
        return true;
    }
    return false;
}

}  // namespace

std::vector<PlacedShape> draw_character(const CharacterData& data, const CharacterPose& pose) {
    const Rig& rig = *data.rig;
    const bool colored = !rig.moods.empty();
    const MoodColors mood = colored ? mood_colors(rig, data.mood) : MoodColors{};
    std::vector<PlacedShape> out;

    if (rig.walks()) {
        // A soft patch on the floor keeps the feet on it. It shrinks as the character leaves the ground.
        const double height = std::max(0.0, -pose.figure.ty);
        ShapeData shadow;
        shadow.kind = ShapeData::Kind::ellipse;
        const double size = 200.0 / (200.0 + height);
        shadow.size = {210.0 * size, 26.0 * size};
        shadow.fill = Color{0x50000000u};
        out.push_back({shadow, place({0.0, -pose.figure.ty}, 0.0)});
    }

    struct Item {
        int z;
        int order;  // Tentacles, then parts, and the face right after the part it is on.
        bool grip = false;  // The end of a tentacle, around what it holds.
    };
    const int tentacles = static_cast<int>(rig.tentacles.size());
    const int parts = static_cast<int>(rig.parts.size());
    std::vector<Item> items;
    // Brings the left arm from in front of the body to between the body and the legs.
    const int far_arm = rig.hands.empty() ? 0 : rig.parts[static_cast<std::size_t>(rig.arms[0].end)].z + 3 - rig.parts[static_cast<std::size_t>(rig.body)].z;
    for (int i = 0; i < tentacles; ++i) items.push_back({rig.tentacles[static_cast<std::size_t>(i)].z, i});
    for (int i = 0; i < parts; ++i)
        if (const RigPart& part = rig.parts[static_cast<std::size_t>(i)]; part.tentacle < 0)
            items.push_back({pose.far_arm_behind && rig.has_part_below(i, rig.arms[0].upper) ? part.z - far_arm : part.z, tentacles + i});
    // What tentacles hold is in front of all of them, but never in front of the face.
    for (int i = 0; i < tentacles; ++i) {
        const std::size_t before = items.size();
        for (int k = 0; k < parts; ++k)
            if (rig.parts[static_cast<std::size_t>(k)].tentacle == i) items.push_back({-1, tentacles + k});
        if (items.size() > before) items.push_back({-1, i, true});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.z < b.z; });

    const RigAnchor& face = rig.anchors.at("face");
    const auto draw_the_face = [&] {
        FaceLayout layout = rig.face;
        if (colored) layout.skin = recolored(Color{0xFF6E6E6Eu}, mood);
        draw_face(layout, pose.face, pose.look, pose.turn, pose.parts[static_cast<std::size_t>(face.part)] * place(face.position, 0.0), out);
    };
    bool face_due = false;
    int face_z = 0;
    for (const Item& item : items) {
        // Details on the same part, such as cheeks, have a higher z than it, and the face goes over them.
        if (face_due && item.z > face_z + 1) {
            draw_the_face();
            face_due = false;
        }
        if (item.order < tentacles) {
            const auto index = static_cast<std::size_t>(item.order);
            draw_tentacle(rig.tentacles[index], pose.tentacles[index], index < 4, mood, rig.ink, out, item.grip ? 17 : 0);
            continue;
        }
        const auto index = static_cast<std::size_t>(item.order - tentacles);
        const RigPart& part = rig.parts[index];
        if (draw_arm(rig, pose, static_cast<int>(index), out)) continue;
        if (part.art && pose.scales[index] > 0.02) {
            const Affine joint = part.on_face ? pose.parts[index] * place({rig.face.shift(pose.turn), 0.0}, 0.0) : pose.parts[index];
            PlacedShape shape{*part.art, joint * place(part.art_offset, 0.0)};
            if (part.recolor && colored) shape.shape.fill = recolored(*shape.shape.fill, mood);
            const Affine where = shape.at;
            out.push_back(std::move(shape));
            if (part.hatch) out.push_back({*part.hatch, where});
            for (const PlacedShape& piece : part.cover) out.push_back({piece.shape, pose.parts[static_cast<std::size_t>(part.parent)] * piece.at});
        }
        if (static_cast<int>(index) == face.part) {
            face_due = true;
            face_z = part.z;
        }
    }
    if (face_due) draw_the_face();
    for (PlacedShape& shape : out) shape.at = pose.figure * shape.at;
    return out;
}

}  // namespace ae
