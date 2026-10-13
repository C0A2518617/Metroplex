"""Near-only Minamo fan faces using the existing metal and rubber materials.

Append nine shallow, outward-facing fans to the shared OBJ buffers. Each fan
uses an octagonal metal backing, four dark pitched blades, four narrow metal
guard bars and a metal hub: 22 triangles, or 198 triangles for all nine fans.
The backs are housed in the existing condenser boxes, so no hidden caps or
cylindrical side walls are necessary.
"""
import math


def append_geometry(vertices, uvs, faces):
    """Append OBJ-style vertices, UVs and (a,b,c,group,material) faces in place."""
    metal, rubber = 9, 38

    def fan(x, y, z, radius, top):
        def point(u, v, depth):
            # Both local coordinate systems wind counterclockwise outward:
            # upper condenser faces point +Y; front faces point +Z.
            if top:
                return (x + u, y + depth, z - v)
            return (x + u, y + v, z + depth)

        def polygon(points, depth, material):
            first = len(vertices) + 1
            for u, v in points:
                vertices.append(point(u * radius, v * radius, depth))
                uvs.append((0.0, 0.0))
            for i in range(1, len(points) - 1):
                faces.append((first, first + i, first + i + 1, "detail", material))

        # A modestly lit metal field avoids the former solid black hole.
        # Use a true center fan so the octagonal outline remains circular.
        first = len(vertices) + 1
        vertices.append(point(0, 0, 0.0))
        uvs.append((0.0, 0.0))
        for i in range(8):
            angle = math.tau * i / 8
            vertices.append(point(radius * math.cos(angle), radius * math.sin(angle), 0.0))
            uvs.append((0.0, 0.0))
        for i in range(8):
            faces.append((first, first + 1 + i, first + 1 + (i + 1) % 8, "detail", metal))

        # Four asymmetric blades read as a fan rather than concentric black
        # discs. All geometry stays strictly within the backing outline.
        for i in range(4):
            angle = math.tau * i / 4
            blade = [
                (.12 * math.cos(angle + .07), .12 * math.sin(angle + .07)),
                (.78 * math.cos(angle - .32), .78 * math.sin(angle - .32)),
                (.73 * math.cos(angle + .32), .73 * math.sin(angle + .32)),
            ]
            polygon(blade, .006, rubber)

        for v in (-.49, -.18, .18, .49):
            half_width = math.sqrt(.85 ** 2 - v ** 2)
            half_height = .012
            polygon([(-half_width, v - half_height), (half_width, v - half_height),
                     (half_width, v + half_height), (-half_width, v + half_height)],
                    .012, metal)
        polygon([(-.085, -.085), (.085, -.085), (.085, .085), (-.085, .085)],
                .015, metal)

    fan(-15.5, 32.43, 3.5, 1.0, True)
    for x, roof in ((-12.0, 31.2), (-8.5, 31.2), (9.0, 26.8), (12.5, 26.8)):
        fan(x, roof + 2.27, -3.5, .80, True)
        fan(x, roof + 1.3, -2.27, .525, False)
