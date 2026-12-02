#include "src/diff_clipped.hpp"

// Clipper2 now comes from deps/ and is linked in as a static library (see CMakeLists.txt).
#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace cd = clipper_diff;
namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Case file (see cases/*.case and README.md):
//
//   # comment
//   name   case_01
//   regime mm-scale
//   cause  orientation-flip
//   note   area=... width=...
//   subject <number of paths>
//     <number of vertices>
//     x y
//     ...
//   clip <number of paths>
//     ...
//
// All coordinates are integers in Slic3r's scaled units (1 unit = 1e-6 mm), the same numbers
// ClipperUtils.cpp works on.
// ---------------------------------------------------------------------------
struct Case {
    std::string name, regime, cause, note;
    cd::Paths   subject;
    cd::Paths   clip;
};

static std::string trim(const std::string &s)
{
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

static bool load_case(const std::string &file, Case &c)
{
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "cannot open %s\n", file.c_str());
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream ls(t);
        std::string        key;
        ls >> key;
        if (key == "subject" || key == "clip") {
            size_t n = 0;
            ls >> n;
            cd::Paths &dst = (key == "subject") ? c.subject : c.clip;
            for (size_t i = 0; i < n; ++i) {
                std::getline(in, line); // vertex count
                std::istringstream cs(trim(line));
                size_t             m = 0;
                cs >> m;
                cd::Path p;
                p.reserve(m);
                for (size_t j = 0; j < m; ++j) {
                    std::getline(in, line);
                    std::istringstream ps(trim(line));
                    cd::Pt             pt;
                    ps >> pt.x >> pt.y;
                    p.push_back(pt);
                }
                dst.push_back(std::move(p));
            }
        } else {
            std::string rest;
            std::getline(ls, rest);
            rest = trim(rest);
            if (key == "name") c.name = rest;
            else if (key == "regime") c.regime = rest;
            else if (key == "cause") c.cause = rest;
            else if (key == "note") c.note = rest;
        }
    }
    if (c.name.empty()) c.name = fs::path(file).stem().string();
    return !c.subject.empty();
}

// ---------------------------------------------------------------------------
// SVG output: one row of three panels, all in the subject's box.
//   panel 1: diff(subject, clip, safety=Yes)
//   panel 2: diff_clipped(subject, clip, safety=Yes)
//   panel 3: where they differ -- green: only in diff, orange: only in diff_clipped
// ---------------------------------------------------------------------------
namespace {

constexpr int  PANEL_W   = 620;
constexpr int  PANEL_H   = 470;
constexpr int  PANEL_GAP = 18;
constexpr int  PANEL_TOP = 30;
constexpr int  PAD       = 10;

struct View {
    double  scale = 1.;
    double  minx = 0., miny = 0.;
    int     panel_x = 0;

    double x(cd::coord_t v) const { return PAD + (double(v) - minx) * scale; }
    double y(cd::coord_t v) const { return PANEL_H - PAD - (double(v) - miny) * scale; }
};

std::string svg_paths(const cd::Paths &paths, const View &v)
{
    std::string d;
    char        buf[96];
    for (const cd::Path &p : paths) {
        if (p.size() < 3) continue;
        for (size_t i = 0; i < p.size(); ++i) {
            std::snprintf(buf, sizeof(buf), "%c%.2f,%.2f", i == 0 ? 'M' : 'L', v.x(p[i].x), v.y(p[i].y));
            d += buf;
        }
        d += "Z";
    }
    return d;
}

void svg_set(std::ostream &os, const cd::Paths &paths, const View &v, const char *fill, const char *stroke, double stroke_width)
{
    const std::string d = svg_paths(paths, v);
    if (d.empty()) return;
    os << "    <path d=\"" << d << "\" fill=\"" << fill << "\" fill-rule=\"nonzero\" stroke=\"" << stroke << "\" stroke-width=\""
       << stroke_width << "\"/>\n";
}

void svg_panel(std::ostream &os, int id, const View &v, const char *title, const cd::Paths &subject, const cd::Paths &clip,
               const cd::Paths &a)
{
    os << "  <g transform=\"translate(" << v.panel_x << "," << PANEL_TOP << ")\">\n";
    os << "    <clipPath id=\"panel" << id << "\"><rect x=\"0\" y=\"0\" width=\"" << PANEL_W << "\" height=\"" << PANEL_H
       << "\"/></clipPath>\n";
    os << "    <rect x=\"0\" y=\"0\" width=\"" << PANEL_W << "\" height=\"" << PANEL_H << "\" fill=\"#ffffff\" stroke=\"#d0d0d0\"/>\n";
    os << "    <text x=\"8\" y=\"-9\" font-family=\"sans-serif\" font-size=\"13\" fill=\"#222\">" << title << "</text>\n";
    os << "    <g clip-path=\"url(#panel" << id << ")\">\n";
    svg_set(os, subject, v, "#ececec", "#8a8a8a", 1.0);
    svg_set(os, clip, v, "rgba(205,60,60,0.30)", "rgba(170,40,40,0.75)", 0.8);
    svg_set(os, a, v, "rgba(45,90,200,0.55)", "#1d3f96", 1.0);
    os << "    </g>\n";
    os << "  </g>\n";
}

} // namespace

static void write_svg(const std::string &file, const Case &c, const cd::Paths &diff_yes, const cd::Paths &diff_clipped_yes,
                      const cd::Paths &only_diff, const cd::Paths &only_clipped, const cd::Distance &d)
{
    const cd::Box box = cd::get_extents(c.subject);
    const double   dx  = std::max(1., double(box.maxx - box.minx));
    const double   dy  = std::max(1., double(box.maxy - box.miny));
    const double   s   = std::min((PANEL_W - 2. * PAD) / dx, (PANEL_H - 2. * PAD) / dy);

    std::ofstream os(file);
    if (!os) return;
    const int total_w = 3 * PANEL_W + 2 * PANEL_GAP;

    os << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << total_w << "\" height=\"" << PANEL_H + PANEL_TOP + 10
       << "\" viewBox=\"0 0 " << total_w << " " << PANEL_H + PANEL_TOP + 10 << "\">\n";
    os << "  <rect width=\"100%\" height=\"100%\" fill=\"#fafafa\"/>\n";
    os << "  <text x=\"8\" y=\"16\" font-family=\"sans-serif\" font-size=\"14\" fill=\"#111\">" << c.name << "  [" << c.regime
       << "]  cause=" << c.cause << "  symmetric difference area=" << std::setprecision(6) << d.area << " unit^2, widest piece=" << d.width
       << " unit</text>\n";

    View v;
    v.scale = s;
    v.minx  = box.minx;
    v.miny  = box.miny;

    v.panel_x = 0;
    svg_panel(os, 1, v, "diff(subject, clip, safety=Yes)", c.subject, c.clip, diff_yes);
    v.panel_x = PANEL_W + PANEL_GAP;
    svg_panel(os, 2, v, "diff_clipped(subject, clip, safety=Yes)", c.subject, c.clip, diff_clipped_yes);
    v.panel_x = 2 * (PANEL_W + PANEL_GAP);
    {
        os << "  <g transform=\"translate(" << v.panel_x << "," << PANEL_TOP << ")\">\n";
        os << "    <clipPath id=\"panel3\"><rect x=\"0\" y=\"0\" width=\"" << PANEL_W << "\" height=\"" << PANEL_H
           << "\"/></clipPath>\n";
        os << "    <rect x=\"0\" y=\"0\" width=\"" << PANEL_W << "\" height=\"" << PANEL_H
           << "\" fill=\"#ffffff\" stroke=\"#d0d0d0\"/>\n";
        os << "    <text x=\"8\" y=\"-9\" font-family=\"sans-serif\" font-size=\"13\" fill=\"#222\">only in diff (green) / only in "
              "diff_clipped (orange)</text>\n";
        os << "    <g clip-path=\"url(#panel3)\">\n";
        svg_set(os, c.subject, v, "none", "#8a8a8a", 1.0);
        svg_set(os, only_diff, v, "rgba(20,140,80,0.65)", "#0c6b3c", 1.0);
        svg_set(os, only_clipped, v, "rgba(230,130,20,0.65)", "#a35b00", 1.0);
        os << "    </g>\n";
        os << "  </g>\n";
    }
    os << "</svg>\n";
}

// ---------------------------------------------------------------------------
// The tool is usually run from this folder, but with CMake the executable sits in build/ (or
// build/Release/), so fall back to the folders next to the executable when the defaults are not
// in the current directory.
static fs::path exe_dir(const char *argv0)
{
    std::error_code ec;
    const fs::path  p = fs::absolute(fs::path(argv0 ? argv0 : ""), ec);
    return ec ? fs::current_path() : p.parent_path();
}

int main(int argc, char **argv)
{
    fs::path cases_dir = argc > 1 ? fs::path(argv[1]) : fs::path("cases");
    fs::path out_dir   = argc > 2 ? fs::path(argv[2]) : fs::path("out");
    if (argc <= 1 && !fs::exists(cases_dir)) {
        const fs::path alt = exe_dir(argv[0]) / ".." / "cases";
        if (fs::exists(alt)) {
            cases_dir = alt;
            if (argc <= 2) out_dir = alt.parent_path() / "out";
        }
    }
    fs::create_directories(out_dir);

    std::printf("Clipper2 %s (linked from deps/clipper2)\n", CLIPPER2_VERSION);
    std::printf("cases: %s\nout:   %s\n\n", fs::absolute(cases_dir).string().c_str(), fs::absolute(out_dir).string().c_str());

    std::vector<fs::path> files;
    for (const auto &e : fs::directory_iterator(cases_dir))
        if (e.is_regular_file() && e.path().extension() == ".case") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        std::fprintf(stderr, "no .case files in %s\n", cases_dir.string().c_str());
        return 1;
    }

    struct Row {
        std::string   name, regime, cause;
        size_t        subject_paths = 0, clip_paths = 0, filtered_paths = 0;
        cd::Distance  no, yes, fix;
        double        clip_area = 0.;
    };
    std::vector<Row> rows;

    for (const fs::path &file : files) {
        Case c;
        if (!load_case(file.string(), c)) continue;

        const cd::Box   box      = cd::subject_box(c.subject);
        const cd::Paths filtered = cd::filter_clip(c.clip, box);
        const cd::Paths offset   = cd::offset_clip(c.clip);

        const cd::Paths diff_no         = cd::diff(c.subject, c.clip, false);
        const cd::Paths diff_clipped_no = cd::diff_clipped(c.subject, c.clip, false);
        const cd::Paths diff_yes         = cd::diff(c.subject, c.clip, true);
        const cd::Paths diff_clipped_yes = cd::diff_clipped(c.subject, c.clip, true);
        const cd::Paths fix              = cd::diff_clipped_offset_first(c.subject, c.clip);

        Row row;
        row.name           = c.name;
        row.regime         = c.regime;
        row.cause          = c.cause;
        row.subject_paths  = c.subject.size();
        row.clip_paths     = c.clip.size();
        row.filtered_paths = filtered.size();
        row.clip_area      = cd::signed_area(offset);
        row.no             = cd::compare(diff_no, diff_clipped_no);
        row.yes            = cd::compare(diff_yes, diff_clipped_yes);
        row.fix            = cd::compare(diff_yes, fix);
        rows.push_back(row);

        // Per-case polygon dump.
        {
            std::ofstream os(out_dir / (c.name + ".txt"));
            os << "case  " << c.name << "\nregime " << c.regime << "\ncause " << c.cause << "\n";
            os << "subject box (inflated by " << cd::SCALED_EPSILON << " units): (" << box.minx << "," << box.miny << ")..(" << box.maxx
               << "," << box.maxy << ")\n";
            os << "\nsubject (" << c.subject.size() << " paths):" << cd::to_string(c.subject) << "\n";
            os << "\nclip (" << c.clip.size() << " paths):" << cd::to_string(c.clip) << "\n";
            os << "\nclip after the bbox filter (" << filtered.size() << " paths):" << cd::to_string(filtered) << "\n";
            os << "\nclip after the safety offset (" << offset.size() << " paths, signed area " << row.clip_area << "):"
               << cd::to_string(offset) << "\n";
            os << "\ndiff(subject, clip, safety=No) (" << diff_no.size() << " paths):" << cd::to_string(diff_no) << "\n";
            os << "\ndiff_clipped(subject, clip, safety=No) (" << diff_clipped_no.size() << " paths):" << cd::to_string(diff_clipped_no)
               << "\n";
            os << "\ndiff(subject, clip, safety=Yes) (" << diff_yes.size() << " paths):" << cd::to_string(diff_yes) << "\n";
            os << "\ndiff_clipped(subject, clip, safety=Yes) (" << diff_clipped_yes.size() << " paths):"
               << cd::to_string(diff_clipped_yes) << "\n";
            os << "\ndiff_clipped implemented as offset-first (" << fix.size() << " paths):" << cd::to_string(fix) << "\n";
            os << "\nmetrics:\n";
            os << "  safety=No : area=" << row.no.area << " unit^2, width=" << row.no.width << " unit\n";
            os << "  safety=Yes: area=" << row.yes.area << " unit^2, width=" << row.yes.width << " unit\n";
            os << "  offset-first vs diff(..,Yes): area=" << row.fix.area << " unit^2, width=" << row.fix.width << " unit\n";
        }

        // The two pieces that differ, for the third SVG panel.
        const cd::Paths only_diff    = cd::difference(diff_yes, diff_clipped_yes);
        const cd::Paths only_clipped = cd::difference(diff_clipped_yes, diff_yes);
        write_svg((out_dir / (c.name + ".svg")).string(), c, diff_yes, diff_clipped_yes, only_diff, only_clipped, row.yes);
    }

    // -----------------------------------------------------------------------
    // Summary files.
    // -----------------------------------------------------------------------
    {
        std::ofstream os(out_dir / "results.csv");
        os << "name,regime,cause,subject_paths,clip_paths,filtered_paths,"
              "no_area,no_width,yes_area,yes_width,offset_first_area,offset_first_width\n";
        os << std::setprecision(10);
        for (const Row &r : rows)
            os << r.name << ',' << r.regime << ',' << r.cause << ',' << r.subject_paths << ',' << r.clip_paths << ',' << r.filtered_paths
               << ',' << r.no.area << ',' << r.no.width << ',' << r.yes.area << ',' << r.yes.width << ',' << r.fix.area << ','
               << r.fix.width << '\n';
    }
    {
        std::ofstream os(out_dir / "summary.txt");
        os << "Clipper2 " << CLIPPER2_VERSION << " (linked from deps/clipper2)\n";
        os << "diff() vs diff_clipped(): 1 coordinate unit = 1 nm, 1 unit^2 = 1e-12 mm^2\n";
        os << "area/width = area and widest piece of the symmetric difference of the two results\n\n";
        os << std::left << std::setw(18) << "case" << std::setw(30) << "regime" << std::setw(24) << "cause" << std::right << std::setw(10)
           << "paths" << std::setw(16) << "No: area" << std::setw(12) << "No: width" << std::setw(16) << "Yes: area" << std::setw(12)
           << "Yes: width" << std::setw(16) << "fix: area" << std::setw(12) << "fix: width" << '\n';
        for (const Row &r : rows) {
            std::ostringstream paths;
            paths << r.clip_paths << "->" << r.filtered_paths;
            os << std::left << std::setw(18) << r.name << std::setw(30) << r.regime << std::setw(24) << r.cause << std::right << std::setw(10)
               << paths.str() << std::setw(16) << std::setprecision(6) << r.no.area << std::setw(12) << r.no.width << std::setw(16)
               << r.yes.area << std::setw(12) << r.yes.width << std::setw(16) << r.fix.area << std::setw(12) << r.fix.width << '\n';
        }
        os << "\npaths = clip paths before -> after the bbox filter\n";
        os << "fix   = diff_clipped reimplemented as filter(offset(clip)) instead of offset(filter(clip))\n";
    }
    {
        std::ofstream os(out_dir / "report.md");
        os << "# diff() vs diff_clipped() with ApplySafetyOffset::Yes\n\n";
        os << "Clipper2 " << CLIPPER2_VERSION << ", linked from `deps/clipper2`.\n\n";
        os << "All numbers are in Slic3r scaled units: 1 unit = 1 nm, 1 unit^2 = 1e-12 mm^2.\n\n";
        os << "| case | regime | cause | clip paths (before -> after filter) | safety=No area / width | safety=Yes area / width | "
              "offset-first area / width |\n";
        os << "|---|---|---|---|---|---|---|\n";
        os << std::setprecision(6);
        for (const Row &r : rows)
            os << "| " << r.name << " | " << r.regime << " | " << r.cause << " | " << r.clip_paths << " -> " << r.filtered_paths << " | "
               << r.no.area << " / " << r.no.width << " | " << r.yes.area << " / " << r.yes.width << " | " << r.fix.area << " / "
               << r.fix.width << " |\n";
        os << "\n`offset-first` is what diff_clipped returns once the safety offset is applied to the whole clip before the bbox "
              "filter; it agrees with diff(..., Yes) up to Clipper2 rounding.\n";
    }

    // -----------------------------------------------------------------------
    // Console table.
    // -----------------------------------------------------------------------
    std::printf("%-14s %-18s %-22s %10s %16s %12s %16s %12s\n", "case", "regime", "cause", "paths", "No: area", "No: width",
                "Yes: area", "Yes: width");
    for (const Row &r : rows) {
        std::ostringstream paths;
        paths << r.clip_paths << "->" << r.filtered_paths;
        std::printf("%-14s %-18s %-22s %10s %16.6g %12.3f %16.6g %12.3f\n", r.name.c_str(), r.regime.c_str(), r.cause.c_str(),
                    paths.str().c_str(), r.no.area, r.no.width, r.yes.area, r.yes.width);
    }
    std::printf("\nwrote %zu cases to %s\n", rows.size(), out_dir.string().c_str());
    return 0;
}





