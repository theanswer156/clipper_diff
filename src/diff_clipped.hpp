// A self-contained copy of the two functions this folder is about:
//
//   Slic3r::diff()          src/libslic3r/ClipperUtils.cpp  (~line 733)
//   Slic3r::diff_clipped()  src/libslic3r/ClipperUtils.cpp  (~line 735)
//
// together with the helpers they depend on: the bbox "clip the clipping polygon" filter and
// the safety offset. The bodies below are line-by-line ports; the only difference is that the
// Slic3r types are replaced by Pt/Path/Paths declared here.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace clipper_diff {

using coord_t = int64_t;

struct Pt {
    coord_t x = 0, y = 0;
    bool operator==(const Pt &o) const { return x == o.x && y == o.y; }
    bool operator!=(const Pt &o) const { return !(*this == o); }
};
using Path  = std::vector<Pt>;
using Paths = std::vector<Path>;

struct Box {
    coord_t minx = 0, miny = 0, maxx = 0, maxy = 0;
    bool    defined = false;
};

// ClipperUtils.hpp: ClipperSafetyOffset, DefaultMiterLimit;
// libslic3r.h: SCALED_EPSILON = scale_(EPSILON) with the default 1e-6 mm scaling.
inline constexpr float  ClipperSafetyOffset = 10.f;
inline constexpr double DefaultMiterLimit   = 3.;
inline constexpr double SCALED_EPSILON      = 100.;

// ---- the two functions -----------------------------------------------------
// subject \ clip. `safety_offset` expands the clipping polygons by ClipperSafetyOffset first.
Paths diff(const Paths &subject, const Paths &clip, bool safety_offset);

// The "optimized" variant: the clipping polygons are first cut down to a box around the subject
// by clip_clipper_polygon_with_subject_bbox(), then diff() runs as usual.
Paths diff_clipped(const Paths &subject, const Paths &clip, bool safety_offset);

// ---- pieces, exposed so a tool can print them ------------------------------
Paths offset_clip(const Paths &clip);                       // c2_clip_paths(clip, ApplySafetyOffset::Yes)
Paths filter_clip(const Paths &clip, const Box &box);       // clip_clipper_polygons_with_subject_bbox()
Path  filter_clip_path(const Path &path, const Box &box);   // clip_clipper_polygon_with_subject_bbox()
Box   subject_box(const Paths &subject);                    // get_extents(subject).inflated(SCALED_EPSILON)

// The same result as diff(subject, clip, true), but with the safety offset applied to the whole
// clip before it is cut down: clipping a path set is not an operation the offset commutes with.
Paths diff_clipped_offset_first(const Paths &subject, const Paths &clip);

// ---- metrics ---------------------------------------------------------------
// Area of the symmetric difference of the two filled regions (NonZero), and a rough width of the
// widest piece of it (area / (perimeter / 2)). 1 unit = 1e-6 mm, so 1 unit^2 = 1e-12 mm^2.
struct Distance {
    double area  = 0.;
    double width = 0.;
};
Distance compare(const Paths &a, const Paths &b);

// a \ b on the filled regions (normalised: a CW ring is a hole).
Paths difference(const Paths &a, const Paths &b);

Box    get_extents(const Paths &paths);
double signed_area(const Paths &paths); // contours CCW / holes CW, so holes subtract
bool   empty(const Paths &paths);

// Text helpers used by the tool's output files.
std::string to_string(const Paths &paths);

} // namespace clipper_diff
