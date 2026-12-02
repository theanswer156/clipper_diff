#include "diff_clipped.hpp"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace clipper_diff {

namespace C2 = Clipper2Lib;

namespace {

C2::Paths64 to_paths64(const Paths &src)
{
    C2::Paths64 out;
    out.reserve(src.size());
    for (const Path &p : src) {
        C2::Path64 &dst = out.emplace_back();
        dst.reserve(p.size());
        for (const Pt &pt : p) dst.emplace_back(pt.x, pt.y);
    }
    return out;
}

Paths from_paths64(const C2::Paths64 &src)
{
    Paths out;
    out.reserve(src.size());
    for (const C2::Path64 &p : src) {
        Path &dst = out.emplace_back();
        dst.reserve(p.size());
        for (const C2::Point64 &pt : p) dst.push_back({pt.x, pt.y});
    }
    return out;
}

// Drops vertices closer than `shortest` to the last kept one, like Clipper1's ShortestEdgeLength.
bool append_offset_path(C2::Paths64 &out, const Path &path, double shortest, C2::EndType end)
{
    int high = int(path.size()) - 1;
    if (high < 0) return false;
    const double shortest2 = shortest * shortest;
    auto same = [shortest2](const auto &a, const auto &b) {
        const double dx = double(a.x - b.x);
        const double dy = double(a.y - b.y);
        return shortest2 > 0. ? dx * dx + dy * dy < shortest2 : dx == 0. && dy == 0.;
    };
    if (end == C2::EndType::Polygon || end == C2::EndType::Joined)
        while (high > 0 && same(path[high], path[0])) --high;
    C2::Path64 dst;
    dst.reserve(high + 1);
    dst.emplace_back(path[0].x, path[0].y);
    for (int i = 1, last = 0; i <= high; ++i)
        if (!same(path[i], path[last])) {
            dst.emplace_back(path[i].x, path[i].y);
            last = i;
        }
    if (end == C2::EndType::Polygon && dst.size() < 3) return false;
    out.emplace_back(std::move(dst));
    return true;
}

void c2_offset_setup(C2::ClipperOffset &co, float delta, C2::JoinType joinType, double miterLimit, double capTolerance = 0.)
{
    const double max_arc_tolerance = std::abs(delta) * 0.25;
    if (joinType == C2::JoinType::Round)
        co.ArcTolerance(miterLimit > 0. ? std::min(miterLimit, max_arc_tolerance) : 0.25);
    else {
        co.MiterLimit(std::max(miterLimit, 2.));
        co.ArcTolerance(std::min(capTolerance > 0. ? capTolerance : 0.25, max_arc_tolerance));
    }
}

// A single group offsets like Clipper1's path by path offset only if every CW path is a hole of a CCW path.
bool c2_offset_as_group(const C2::Paths64 &paths, const std::vector<double> &areas)
{
    std::vector<C2::Rect64> contours;
    for (size_t i = 0; i < paths.size(); ++i)
        if (areas[i] > 0.) contours.emplace_back(C2::GetBounds(paths[i]));
    for (size_t i = 0; i < paths.size(); ++i)
        if (areas[i] < 0.) {
            const C2::Rect64 hole = C2::GetBounds(paths[i]);
            if (std::none_of(contours.begin(), contours.end(), [&hole](const C2::Rect64 &r) {
                    return r.left < hole.left && r.right > hole.right && r.top < hole.top && r.bottom > hole.bottom;
                }))
                return false;
        }
    return true;
}

void c2_clip(C2::ClipType type, const C2::Paths64 &subject, const C2::Paths64 &clip, C2::FillRule fill, C2::Paths64 &out)
{
    C2::Clipper64 clipper;
    // Clipper2 keeps collinear vertices by default, Clipper1 removed them.
    clipper.PreserveCollinear(false);
    clipper.AddSubject(subject);
    if (!clip.empty()) clipper.AddClip(clip);
    clipper.Execute(type, fill, out);
}

void c2_offset_closed_paths(C2::Paths64 &&paths, float delta, C2::JoinType joinType, double miterLimit, C2::Paths64 &out)
{
    std::vector<double> areas;
    areas.reserve(paths.size());
    for (const C2::Path64 &path : paths) areas.emplace_back(C2::Area(path));
    C2::ClipperOffset co;
    c2_offset_setup(co, delta, joinType, miterLimit);
    if (c2_offset_as_group(paths, areas)) {
        // Clipper2 would grow degenerate paths even for a negative offset.
        if (delta < 0. && std::all_of(areas.begin(), areas.end(), [](double a) { return a == 0.; })) return;
        co.AddPaths(paths, joinType, C2::EndType::Polygon);
        co.Execute(delta, out);
        return;
    }
    C2::Paths64 offsetted, single;
    for (size_t i = 0; i < paths.size(); ++i) {
        if (areas[i] == 0. && delta < 0.) continue;
        co.Clear();
        co.AddPath(paths[i], joinType, C2::EndType::Polygon);
        // Clipper2 reverses a lone CW path, so the flipped sign shrinks it as a hole.
        co.Execute(areas[i] < 0. ? -delta : delta, single);
        for (C2::Path64 &p : single) offsetted.emplace_back(std::move(p));
        single.clear();
    }
    c2_clip(C2::ClipType::Union, offsetted, {}, delta > 0. ? C2::FillRule::NonZero : C2::FillRule::Positive, out);
}

void c2_offset_closed(const Paths &src, float delta, C2::JoinType joinType, double miterLimit, C2::Paths64 &out)
{
    const double shortest = std::abs(delta * 0.005);
    C2::Paths64  paths;
    paths.reserve(src.size());
    for (const Path &path : src) append_offset_path(paths, path, shortest, C2::EndType::Polygon);
    c2_offset_closed_paths(std::move(paths), delta, joinType, miterLimit, out);
}

C2::Paths64 c2_clip_paths(const Paths &clip, bool safety_offset)
{
    if (!safety_offset) return to_paths64(clip);
    C2::Paths64 out;
    c2_offset_closed(clip, ClipperSafetyOffset, C2::JoinType::Miter, DefaultMiterLimit, out);
    return out;
}

// _clipper(ctDifference, ...) from ClipperUtils.cpp.
Paths clip_difference(const Paths &subject, const C2::Paths64 &clip_paths64)
{
    C2::Paths64 out;
    c2_clip(C2::ClipType::Difference, to_paths64(subject), clip_paths64, C2::FillRule::NonZero, out);
    return from_paths64(out);
}

} // namespace

// ---------------------------------------------------------------------------
// clip_clipper_polygon_with_subject_bbox(), verbatim.
// ---------------------------------------------------------------------------
Path filter_clip_path(const Path &src, const Box &bbox)
{
    Path         out;
    const size_t cnt = src.size();
    if (cnt < 3) return out;

    enum class Side { Left = 1, Right = 2, Top = 4, Bottom = 8 };

    auto sides = [&bbox](const Pt &p) {
        return int(p.x < bbox.minx) * int(Side::Left) + int(p.x > bbox.maxx) * int(Side::Right) + int(p.y < bbox.miny) * int(Side::Bottom) +
               int(p.y > bbox.maxy) * int(Side::Top);
    };

    int          sides_prev = sides(src.back());
    int          sides_this = sides(src.front());
    const size_t last       = cnt - 1;
    for (size_t i = 0; i < last; ++i) {
        int sides_next = sides(src[i + 1]);
        if ( // This point is inside. Take it.
            sides_this == 0 ||
            // Either this point is outside and previous or next is inside, or
            // the edge possibly cuts corner of the bounding box.
            (sides_prev & sides_this & sides_next) == 0) {
            out.emplace_back(src[i]);
            sides_prev = sides_this;
        }
        sides_this = sides_next;
    }

    // Never produce just a single point output polygon.
    if (!out.empty()) {
        if (int sides_next = sides(out.front());
            // The last point is inside. Take it.
            sides_this == 0 || (sides_prev & sides_this & sides_next) == 0)
            out.emplace_back(src.back());
    }
    return out;
}

Paths filter_clip(const Paths &src, const Box &bbox)
{
    Paths out;
    out.reserve(src.size());
    for (const Path &p : src) out.emplace_back(filter_clip_path(p, bbox));
    out.erase(std::remove_if(out.begin(), out.end(), [](const Path &polygon) { return polygon.empty(); }), out.end());
    return out;
}

Box get_extents(const Paths &paths)
{
    Box  b;
    bool first = true;
    for (const Path &p : paths)
        for (const Pt &pt : p) {
            if (first) {
                b.minx = b.maxx = pt.x;
                b.miny = b.maxy = pt.y;
                b.defined = true;
                first     = false;
            } else {
                b.minx = std::min(b.minx, pt.x);
                b.maxx = std::max(b.maxx, pt.x);
                b.miny = std::min(b.miny, pt.y);
                b.maxy = std::max(b.maxy, pt.y);
            }
        }
    return b;
}

// get_extents(subject).inflated(SCALED_EPSILON); BoundingBox::offset() does not test `defined`.
Box subject_box(const Paths &subject)
{
    Box b = get_extents(subject);
    b.minx -= coord_t(SCALED_EPSILON);
    b.miny -= coord_t(SCALED_EPSILON);
    b.maxx += coord_t(SCALED_EPSILON);
    b.maxy += coord_t(SCALED_EPSILON);
    return b;
}

// ---------------------------------------------------------------------------
// The two functions.
// ---------------------------------------------------------------------------
Paths diff(const Paths &subject, const Paths &clip, bool safety_offset)
{
    return clip_difference(subject, c2_clip_paths(clip, safety_offset));
}

Paths diff_clipped(const Paths &subject, const Paths &clip, bool safety_offset)
{
    return diff(subject, filter_clip(clip, subject_box(subject)), safety_offset);
}

Paths offset_clip(const Paths &clip) { return from_paths64(c2_clip_paths(clip, true)); }

Paths diff_clipped_offset_first(const Paths &subject, const Paths &clip)
{
    // Offset the whole clip first, then cut the offset result down to the subject's box. Unlike the
    // filter, the safety offset is not a per-path local operation, so the order matters.
    return clip_difference(subject, to_paths64(filter_clip(offset_clip(clip), subject_box(subject))));
}

// ---------------------------------------------------------------------------
// Metrics.
// ---------------------------------------------------------------------------
double signed_area(const Paths &paths)
{
    double s = 0.;
    for (const Path &p : paths) s += C2::Area(to_paths64(Paths{p})[0]);
    return s;
}

Paths normalized(const Paths &paths)
{
    return from_paths64(C2::BooleanOp(C2::ClipType::Union, C2::FillRule::NonZero, to_paths64(paths), C2::Paths64{}));
}

Distance compare(const Paths &a, const Paths &b)
{
    Distance d;
    const Paths ua = normalized(a);
    const Paths ub = normalized(b);
    const Paths pieces[2] = {
        from_paths64(C2::BooleanOp(C2::ClipType::Difference, C2::FillRule::NonZero, to_paths64(ua), to_paths64(ub))),
        from_paths64(C2::BooleanOp(C2::ClipType::Difference, C2::FillRule::NonZero, to_paths64(ub), to_paths64(ua))),
    };
    for (const Paths &piece : pieces) {
        d.area += std::abs(signed_area(piece));
        for (const Path &p : piece) {
            double per = 0.;
            for (size_t i = 0; i < p.size(); ++i) {
                const Pt &u = p[i], &v = p[(i + 1) % p.size()];
                per += std::sqrt(double(u.x - v.x) * (u.x - v.x) + double(u.y - v.y) * (u.y - v.y));
            }
            if (per > 0.) d.width = std::max(d.width, std::abs(signed_area(Paths{p})) / (per / 2.));
        }
    }
    return d;
}

Paths difference(const Paths &a, const Paths &b)
{
    return from_paths64(C2::BooleanOp(C2::ClipType::Difference, C2::FillRule::NonZero, to_paths64(normalized(a)), to_paths64(normalized(b))));
}

bool empty(const Paths &paths)
{
    for (const Path &p : paths)
        if (p.size() >= 3) return false;
    return true;
}

std::string to_string(const Paths &paths)
{
    std::string s;
    for (size_t i = 0; i < paths.size(); ++i) {
        s += "\n    p" + std::to_string(i) + " = [";
        for (size_t j = 0; j < paths[i].size(); ++j) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%s(%lld,%lld)", j ? "," : "", (long long)paths[i][j].x, (long long)paths[i][j].y);
            s += buf;
        }
        s += "]";
    }
    if (s.empty()) s = " {}";
    return s;
}

} // namespace clipper_diff
