#pragma once

#include "engine/graphics/product_geometry.h"

namespace metroplex::graphics::product::liftback {

namespace wheel_detail {
inline constexpr double wheel_pi = 3.14159265358979323846;
inline constexpr double rolling_radius = .345;
struct Section { double radius, depth; };

inline Point polar(double radius, double angle, double depth, double side) {
    return {radius * std::cos(angle), radius * std::sin(angle), side * depth};
}

// The meridian, rather than a radial-only normal, describes both the rounded
// tyre shoulders and the concave inside of the alloy barrel. Positive depth
// always points out of the car, on either side of the shared vehicle model.
inline void revolve(Builder b, std::span<const Section> section, unsigned segments,
    double side, Color color) {
    const auto first = static_cast<std::uint32_t>(b.mesh.vertices.size());
    for (unsigned j = 0; j < section.size(); ++j) {
        const auto& a = section[j ? j - 1 : j];
        const auto& c = section[std::min<std::size_t>(j + 1, section.size() - 1)];
        const double nr = c.depth - a.depth, nz = a.radius - c.radius;
        for (unsigned i = 0; i < segments; ++i) {
            const double angle = 2 * wheel_pi * i / segments;
            b.vertex(polar(section[j].radius, angle, section[j].depth, side),
                {nr * std::cos(angle), nr * std::sin(angle), side * nz}, color);
        }
    }
    for (unsigned j = 0; j + 1 < section.size(); ++j) {
        for (unsigned i = 0; i < segments; ++i) {
            const auto a = first + j * segments + i;
            const auto c = first + j * segments + (i + 1) % segments;
            if (side > 0)
                b.mesh.indices.insert(b.mesh.indices.end(),
                    {a, c, a + segments, c, c + segments, a + segments});
            else
                b.mesh.indices.insert(b.mesh.indices.end(),
                    {a + segments, c, a, a + segments, c + segments, c});
        }
    }
}

inline void face(Builder b, std::span<const Point> contour, double side, Color color) {
    for (unsigned i = 1; i + 1 < contour.size(); ++i) {
        if (side > 0) b.triangle(contour[0], contour[i], contour[i + 1], color);
        else b.triangle(contour[0], contour[i + 1], contour[i], color);
    }
}

inline void disk(Builder b, double radius, double depth, double side,
    unsigned segments, Color color) {
    const auto first = static_cast<std::uint32_t>(b.mesh.vertices.size());
    b.vertex({0, 0, side * depth}, {0, 0, side}, color);
    for (unsigned i = 0; i < segments; ++i)
        b.vertex(polar(radius, 2 * wheel_pi * i / segments, depth, side),
            {0, 0, side}, color);
    for (unsigned i = 0; i < segments; ++i) {
        const auto a = first + i + 1, c = first + (i + 1) % segments + 1;
        if (side > 0) b.mesh.indices.insert(b.mesh.indices.end(), {first, a, c});
        else b.mesh.indices.insert(b.mesh.indices.end(), {first, c, a});
    }
}

inline void caliper(Builder b, double side, Color color) {
    // A restrained, fixed cast-metal caliper. Only the rim/spokes/lugs rotate;
    // this component steers with the front wheel but never follows its travel.
    constexpr double x0 = -.207, x1 = -.148, y0 = -.040, y1 = .108;
    constexpr double d0 = .043, d1 = .080;
    const std::array<Point, 4> outer{{{x0, y0, side * d1}, {x1, y0, side * d1},
        {x1, y1, side * d1}, {x0, y1, side * d1}}};
    const std::array<Point, 4> inner{{{x0, y0, side * d0}, {x1, y0, side * d0},
        {x1, y1, side * d0}, {x0, y1, side * d0}}};
    face(b, outer, side, color);
    face(b, inner, -side, color);
    for (unsigned i = 0; i < 4; ++i) {
        const auto j = (i + 1) % 4;
        if (side > 0) b.quad(inner[i], inner[j], outer[j], outer[i], color);
        else b.quad(outer[i], outer[j], inner[j], inner[i], color);
    }
}

inline void spoke(Builder b, double angle, double side, bool high_detail,
    Color graphite, Color machined) {
    // Wide, swept aero vanes with open apertures between them. They have real
    // thickness and a gently raised face; there is no opaque backing disk to
    // hide the brake and rim barrel. The narrow machined facet catches light.
    constexpr std::array<Section, 6> outline{{{.055, -.48}, {.174, -.29},
        {.244, -.115}, {.244, .12}, {.166, .39}, {.055, .46}}};
    constexpr std::array<double, 6> depths{{.111, .108, .102, .106, .116, .119}};
    std::array<Point, 6> front{}, rear{};
    for (unsigned i = 0; i < outline.size(); ++i) {
        front[i] = polar(outline[i].radius, angle + outline[i].depth, depths[i], side);
        rear[i] = front[i];
        rear[i][2] -= side * .018;
    }
    if (high_detail) {
        face(b, front, side, graphite);
        face(b, rear, -side, graphite);
        for (unsigned i = 0; i < front.size(); ++i) {
            const auto j = (i + 1) % static_cast<unsigned>(front.size());
            if (side > 0) b.quad(rear[i], rear[j], front[j], front[i], graphite);
            else b.quad(front[i], front[j], rear[j], rear[i], graphite);
        }
        // A separate sloping face, inset from the perimeter of the vane.
        const std::array<Point, 4> facet{{
            polar(.075, angle + .25, .1195, side),
            polar(.225, angle + .075, .1095, side),
            polar(.165, angle + .335, .1165, side),
            polar(.075, angle + .37, .1200, side)}};
        face(b, facet, side, machined);
    } else {
        const std::array<Point, 4> simplified{{front[0], front[2], front[3], front[5]}};
        std::array<Point, 4> back{};
        for (unsigned i = 0; i < 4; ++i) {
            back[i] = simplified[i];
            back[i][2] -= side * .018;
        }
        face(b, simplified, side, graphite);
        face(b, back, -side, graphite);
        for (unsigned i = 0; i < 4; ++i) {
            const auto j = (i + 1) % 4;
            if (side > 0) b.quad(back[i], back[j], simplified[j], simplified[i], graphite);
            else b.quad(simplified[i], simplified[j], back[j], back[i], graphite);
        }
        const std::array<Point, 3> facet{{
            polar(.075, angle + .27, .1195, side),
            polar(.224, angle + .08, .1095, side),
            polar(.125, angle + .34, .1195, side)}};
        face(b, facet, side, machined);
    }
}

inline void append_one(Builder wheel, double side, double travel, unsigned lod, float alpha) {
    auto tyre = wheel;
    tyre.flags = vehicle_material_with(wheel.flags, vehicle_material_rubber);
    auto alloy = wheel;
    alloy.flags = vehicle_material_with(wheel.flags, vehicle_material_metal);
    auto plastic = wheel;
    plastic.flags = vehicle_material_with(wheel.flags, vehicle_material_plastic);
    const Color rubber{.042F, .044F, .046F, alpha};
    const Color graphite{.245F, .258F, .268F, alpha};
    const Color bright{.49F, .515F, .53F, alpha};
    const Color barrel{.15F, .163F, .173F, alpha};
    const Color rotor{.31F, .325F, .33F, alpha};
    const Color dark{.042F, .046F, .049F, alpha};
    const double phase = -std::fmod(travel / rolling_radius, 2 * wheel_pi);

    if (lod >= 2) {
        constexpr unsigned segments = 12;
        constexpr std::array<Section, 3> profile{{{.278, -.096},
            {rolling_radius, 0}, {.278, .106}}};
        revolve(tyre, profile, segments, side, rubber);
        disk(tyre, .278, .096, -side, segments, rubber);
        disk(tyre, .278, .106, side, segments, rubber);
        disk(alloy, .257, .109, side, segments, barrel);
        for (unsigned i = 0; i < 5; ++i) {
            const double angle = phase + 2 * wheel_pi * i / 5;
            const std::array<Point, 4> vane{{polar(.050, angle - .45, .112, side),
                polar(.244, angle - .14, .112, side),
                polar(.244, angle + .13, .112, side),
                polar(.070, angle + .46, .112, side)}};
            face(alloy, vane, side, bright);
        }
        disk(plastic, .053, .115, side, 6, dark);
        return;
    }

    const bool high_detail = lod == 0;
    const unsigned segments = high_detail ? 40U : 28U;
    constexpr std::array<Section, 10> rounded_tyre{{
        {.263, -.095}, {.281, -.108}, {.309, -.106}, {.335, -.091},
        {rolling_radius, -.062}, {rolling_radius, .062},
        {.335, .091}, {.309, .106}, {.281, .108}, {.263, .095}}};
    constexpr std::array<Section, 6> simple_tyre{{
        {.263, -.101}, {.319, -.105}, {rolling_radius, -.063},
        {rolling_radius, .063}, {.319, .105}, {.263, .101}}};
    if (high_detail) revolve(tyre, rounded_tyre, segments, side, rubber);
    else revolve(tyre, simple_tyre, segments, side, rubber);

    // A rolled outer lip turns inward into the visible barrel. The long
    // interior surface supplies depth without covering the spoke apertures.
    constexpr std::array<Section, 5> rim{{{.263, .095}, {.267, .108},
        {.255, .118}, {.242, .107}, {.237, -.074}}};
    constexpr std::array<Section, 4> simple_rim{{{.264, .097}, {.266, .115},
        {.242, .106}, {.237, -.074}}};
    if (high_detail) revolve(alloy, rim, segments, side, graphite);
    else revolve(alloy, simple_rim, segments, side, graphite);

    // The brake is recessed by roughly five centimetres behind the wheel
    // face. Its annulus remains visible through the five open spoke gaps.
    constexpr std::array<Section, 4> brake{{{.071, .049}, {.207, .049},
        {.207, .056}, {.071, .056}}};
    constexpr std::array<Section, 2> simple_brake{{{.207, .056}, {.071, .056}}};
    if (high_detail) revolve(alloy, brake, 20, side, rotor);
    else revolve(alloy, simple_brake, 14, side, rotor);
    caliper(alloy, side, {.21F, .22F, .225F, alpha});

    for (unsigned i = 0; i < 5; ++i)
        spoke(alloy, phase + 2 * wheel_pi * i / 5, side, high_detail, graphite, bright);

    constexpr std::array<Section, 2> hub{{{.055, .093}, {.055, .119}}};
    revolve(alloy, hub, high_detail ? 20U : 12U, side, graphite);
    disk(plastic, .055, .120, side, high_detail ? 20U : 12U, dark);
    if (high_detail) {
        // Five small bolt heads move with the wheel, unlike the brake caliper.
        for (unsigned i = 0; i < 5; ++i) {
            const double a = phase + 2 * wheel_pi * i / 5;
            const auto center = polar(.076, a, .120, side);
            const auto first = static_cast<std::uint32_t>(wheel.mesh.vertices.size());
            alloy.vertex(center, {0, 0, side}, bright);
            for (unsigned j = 0; j < 6; ++j) {
                const double t = 2 * wheel_pi * j / 6;
                alloy.vertex({center[0] + .008 * std::cos(t),
                    center[1] + .008 * std::sin(t), center[2]}, {0, 0, side}, bright);
            }
            for (unsigned j = 0; j < 6; ++j) {
                const auto p = first + 1 + j, q = first + 1 + (j + 1) % 6;
                if (side > 0) wheel.mesh.indices.insert(wheel.mesh.indices.end(), {first, p, q});
                else wheel.mesh.indices.insert(wheel.mesh.indices.end(), {first, q, p});
                const double t = 2 * wheel_pi * j / 6, u = 2 * wheel_pi * (j + 1) / 6;
                const Point bolt_inner_start{center[0] + .008 * std::cos(t),
                    center[1] + .008 * std::sin(t), side * .108};
                const Point bolt_inner_end{center[0] + .008 * std::cos(u),
                    center[1] + .008 * std::sin(u), side * .108};
                const Point bolt_outer_end{bolt_inner_end[0], bolt_inner_end[1], center[2]},
                    bolt_outer_start{bolt_inner_start[0], bolt_inner_start[1], center[2]};
                if (side > 0) alloy.quad(bolt_inner_start, bolt_inner_end,
                    bolt_outer_end, bolt_outer_start, graphite);
                else alloy.quad(bolt_outer_start, bolt_outer_end,
                    bolt_inner_end, bolt_inner_start, graphite);
            }
        }
    }
}
} // namespace wheel_detail

inline void append_wheels(Builder body, Color paint, double travel, double steering, unsigned lod) {
    constexpr double wheel_axle_offset = 1.375, wheel_track_half = .787;
    const double c = std::cos(body.heading), s = std::sin(body.heading);
    for (double axle_position : {-wheel_axle_offset, wheel_axle_offset}) {
        for (double side : {-1., 1.}) {
            auto wheel = body;
            wheel.x += axle_position * c - side * wheel_track_half * s;
            wheel.y += wheel_detail::rolling_radius;
            wheel.z += axle_position * s + side * wheel_track_half * c;
            wheel.heading += axle_position > 0 ? steering : 0;
            wheel_detail::append_one(wheel, side, travel, lod, paint[3]);
        }
    }
}
} // namespace metroplex::graphics::product::liftback
