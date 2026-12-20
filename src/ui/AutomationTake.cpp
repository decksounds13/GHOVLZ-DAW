#include "ui/AutomationTake.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ghovlz {
namespace {
using Points = std::vector<AutoPoint>;
constexpr double guard = 1e-5; // Shorter than a sample at 120 BPM / 48 kHz.

auto lower(Points& points, double q) {
    return std::lower_bound(points.begin(), points.end(), q,
                            [](const AutoPoint& p, double t) { return p.quarter < t; });
}

// Insert a guard on the existing envelope without straightening the original
// curve. The rational shape splits exactly into two shapes of the same family.
void split(Points& points, double q, bool discrete) {
    auto b = lower(points, q);
    if (b != points.end() && b->quarter == q) return;
    AutoPoint node{q, points.front().value};
    if (b != points.begin()) {
        auto& a = *(b - 1);
        node.value = a.value;
        if (b != points.end() && !discrete) {
            const float f = float((q - a.quarter) / (b->quarter - a.quarter));
            node.value += (b->value - a.value) * automationShape(f, a.curve);
            const float k = a.curve > 0 ? 1 + 7 * a.curve : 1 / (1 - 7 * a.curve);
            const float mid = k + (1 - k) * f;
            const auto curve = [](float z) { return std::clamp((z >= 1 ? z - 1 : 1 - 1 / z) / 7, -1.f, 1.f); };
            a.curve = curve(k / mid);
            node.curve = curve(mid);
        }
    }
    points.insert(b, node);
}

void append(Points& points, double q, float value) {
    if (!points.empty() && points.back().quarter == q) {
        points.back().value = value;
        return;
    }
    if (points.size() > 1 && points.back().value == value && points[points.size()-2].value == value)
        points.back().quarter = q;
    else points.push_back({q, value});
}

// Intersect in absolute time first. Clamping each input event to the clip
// would overwrite a boundary with the last value recorded outside the clip.
bool crop(Points& points, double origin, double duration, bool discrete) {
    if (points.empty()) return false;
    const double limit = origin + duration;
    if (points.back().quarter < origin || points.front().quarter > limit) return false;
    if (points.front().quarter < origin) {
        split(points, origin, discrete);
        points.erase(points.begin(), lower(points, origin));
    }
    if (points.back().quarter > limit) {
        split(points, limit, discrete);
        points.erase(lower(points, limit) + 1, points.end());
    }
    for (auto& p : points) p.quarter = p.quarter == limit ? duration : p.quarter - origin;
    return true;
}

void punch(Points& old, const Points& take, bool discrete, double duration, std::optional<float> base) {
    const double first = take.front().quarter, last = take.back().quarter;
    if (old.empty() && base) old.push_back({0, *base});
    if (!old.empty()) {
        auto before = lower(old, first);
        if (first > 0 && (before == old.begin() || (before-1)->quarter < first - guard))
            split(old, std::max(0., first - guard), discrete);
        auto after = std::upper_bound(old.begin(), old.end(), last,
                                     [](double t, const AutoPoint& p) { return t < p.quarter; });
        if (last < duration && (after == old.end() || after->quarter > last + guard))
            split(old, std::min(duration, last + guard), discrete);
    }
    auto a = lower(old, first);
    auto b = std::upper_bound(a, old.end(), last, [](double t, const AutoPoint& p) { return t < p.quarter; });
    if (a != old.begin()) (a - 1)->curve = 0;
    const auto pos = old.erase(a, b);
    old.insert(pos, take.begin(), take.end());
}
} // namespace

void AutomationTake::clear() {
    controls.clear();
    active = false;
}

void AutomationTake::begin(double q, double loopStart, double loopEnd, bool looping) {
    clear();
    if (!std::isfinite(q)) return;
    start = position = q;
    left = loopStart;
    right = loopEnd;
    loop = looping && std::isfinite(left) && std::isfinite(right) && right > left;
    active = true;
}

void AutomationTake::setBase(const std::string& id, float value) {
    if (active && !id.empty() && std::isfinite(value)) controls[id].base = value;
}

void AutomationTake::setParent(const std::string& id, const Lane& track) {
    if (active && !id.empty() && track.enabled && !track.points.empty())
        controls[id].parent = track.points;
}

void AutomationTake::advance(double q) {
    if (q < position) {
        const bool wrap = loop && left <= q && position <= right;
        start = wrap ? left : q;
        for (auto& [id, control] : controls) {
            if (control.passes.empty() || control.passes.back().empty()) continue;
            auto& pass = control.passes.back();
            const float held = pass.back().value;
            append(pass, wrap ? right : position, held);
            // A backward seek outside the loop is a break, not a swipe through
            // every control value between the two transport positions.
            auto& next = control.passes.emplace_back();
            if (wrap) next.push_back({left, held});
        }
    }
    position = q;
}

void AutomationTake::write(const std::string& id, double q, float value, bool discrete) {
    if (!active || id.empty() || !std::isfinite(q) || !std::isfinite(value)) return;
    advance(q);
    auto& control = controls[id];
    control.discrete = discrete;
    if (control.passes.empty()) control.passes.emplace_back();
    auto& pass = control.passes.back();
    if (pass.empty() && start < q) pass.push_back({start, value});
    append(pass, q, value);
}

bool AutomationTake::commit(std::vector<Lane>& lanes, double endQ, double clipStart, double clipLength) {
    if (!active || !std::isfinite(endQ) || !std::isfinite(clipLength) || clipLength < 0 ||
        (clipLength > 0 && !std::isfinite(clipStart + clipLength))) {
        clear();
        return false;
    }
    advance(endQ);
    const double origin = clipLength > 0 ? clipStart : 0;
    const double duration = clipLength > 0 ? clipLength : std::numeric_limits<double>::infinity();
    bool changed = false;
    for (auto& [id, control] : controls) {
        if (control.passes.empty()) continue;
        auto& tail = control.passes.back();
        if (!tail.empty()) append(tail, endQ, tail.back().value);
        auto lane = std::find_if(lanes.begin(), lanes.end(), [&](const Lane& l) { return l.id == id; });
        // Process chronologically. A later loop pass wins only where it overlaps.
        for (auto& pass : control.passes) {
            if (!crop(pass, origin, duration, control.discrete)) continue;
            if (lane == lanes.end()) {
                lanes.push_back({id, {}});
                lane = lanes.end() - 1;
            }
            if (lane->points.empty() && clipLength > 0 && !control.parent.empty()) {
                auto& parent = control.parent;
                split(parent, origin, control.discrete);
                split(parent, origin + duration, control.discrete);
                crop(parent, origin, duration, control.discrete);
                lane->points = std::move(parent);
            }
            // Some VST3 editors report an entire adjustment in one UI event.
            // Keep it audible at the next block, respecting nearby points.
            if ((control.discrete || pass.size()==1) && &pass == &tail) {
                const double from = pass.front().quarter;
                const double to = pass.back().quarter;
                double until = std::min(duration, from + (control.discrete?.25:.0625));
                if (loop && to + origin >= left && to + origin <= right) until = std::min(until, right - origin);
                auto next = std::upper_bound(lane->points.begin(), lane->points.end(), to,
                                             [](double t, const AutoPoint& p) { return t < p.quarter; });
                if (next != lane->points.end()) until = std::min(until, next->quarter - guard);
                if (until > to) append(pass, until, pass.back().value);
            }
            punch(lane->points, pass, control.discrete, duration, control.base);
            lane->enabled = true;
            changed = true;
        }
    }
    clear();
    return changed;
}
} // namespace ghovlz
