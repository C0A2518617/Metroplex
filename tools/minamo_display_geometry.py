"""Small reusable display meshes for Minamo's shallow near-LOD sales bays.

All faces use existing opaque material slots.  The meshes supplement the
photographic room backing; they deliberately leave most of each window open.
"""


def append_displays(vertices, uvs, faces, *, varied=False):
    start_faces = len(faces)
    start_vertices = len(vertices)

    def mesh(points, polygons, material):
        start = len(vertices)
        vertices.extend(points)
        uvs.extend([(0, 0)] * len(points))
        for polygon in polygons:
            for i in range(1, len(polygon) - 1):
                faces.append(tuple(start + k + 1 for k in (polygon[0], polygon[i], polygon[i + 1])) + ('detail', material))

    def quad(points, material):
        mesh(points, [(0, 1, 2, 3)], material)

    def frustum(x, bottom, top, z, lower_half, upper_half, depth, material):
        points = [(x - lower_half, bottom, z - depth), (x + lower_half, bottom, z - depth),
                  (x + lower_half, bottom, z + depth), (x - lower_half, bottom, z + depth),
                  (x - upper_half, top, z - depth), (x + upper_half, top, z - depth),
                  (x + upper_half, top, z + depth), (x - upper_half, top, z + depth)]
        mesh(points, [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2),
                      (2, 6, 7, 3), (3, 7, 4, 0)], material)

    def mannequin(x, floor, z, material, skirt):
        # Eight triangles give an unmarked head without a high-segment sphere.
        cy = floor + 1.76
        mesh([(x, cy + .14, z), (x, cy - .14, z), (x - .115, cy, z),
              (x, cy, z + .11), (x + .115, cy, z), (x, cy, z - .11)],
             [(0, 2, 3), (0, 3, 4), (0, 4, 5), (0, 5, 2),
              (1, 3, 2), (1, 4, 3), (1, 5, 4), (1, 2, 5)], 7)
        frustum(x, floor + .91, floor + 1.56, z, .29 if skirt else .17, .225, .12, material)
        # Crossed narrow stand sheets are visible from either side of the bay.
        quad([(x - .018, floor + .03, z), (x + .018, floor + .03, z),
              (x + .018, floor + 1.65, z), (x - .018, floor + 1.65, z)], 9)
        quad([(x, floor + .03, z - .018), (x, floor + 1.65, z - .018),
              (x, floor + 1.65, z + .018), (x, floor + .03, z + .018)], 9)
        quad([(x - .24, floor + .03, z - .20), (x - .24, floor + .03, z + .20),
              (x + .24, floor + .03, z + .20), (x + .24, floor + .03, z - .20)], 4)

    def hanging_garment(x, floor, z, material):
        # Closed triangular prism: solid shoulders and front/back depth, 8 faces.
        mesh([(x - .24, floor + .66, z - .075), (x + .24, floor + .66, z - .075),
              (x, floor + 1.39, z - .075), (x - .24, floor + .66, z + .075),
              (x + .24, floor + .66, z + .075), (x, floor + 1.39, z + .075)],
             [(0, 2, 1), (3, 4, 5), (0, 1, 4, 3), (1, 2, 5, 4), (2, 0, 3, 5)], material)

    def rack(x, floor, z, variant):
        for px in (x - .75, x + .75):
            quad([(px - .025, floor + .05, z), (px + .025, floor + .05, z),
                  (px + .025, floor + 1.57, z), (px - .025, floor + 1.57, z)], 9)
        quad([(x - .78, floor + 1.52, z), (x + .78, floor + 1.52, z),
              (x + .78, floor + 1.57, z), (x - .78, floor + 1.57, z)], 9)
        for y in (floor + .12, floor + .44):
            quad([(x - .78, y, z - .23), (x - .78, y, z + .23),
                  (x + .78, y, z + .23), (x + .78, y, z - .23)], 4)
        hanging_garment(x - .33, floor, z, (7, 22, 24)[variant % 3])
        hanging_garment(x + .33, floor, z, (7, 22, 24)[(variant + 1) % 3])

    bays = 0
    for wing, floors in ((-10.5, 4), (10.5, 3)):
        for floor_index in range(floors):
            floor = 5.79 + floor_index * 4.4
            if varied:
                # Revision 4: let the distinct photographic departments carry
                # their products, with sparse asymmetrical foreground anchors.
                # The quiet top floor deliberately has no mannequin silhouette.
                if floor_index == 3:
                    continue
                side = -1 if (floor_index + int(wing > 0)) % 2 else 1
                mannequin(wing + side * 4.333 + .25 * side, floor, 7.1,
                          (7, 15, 24)[floor_index], floor_index == 0)
                if floor_index == 0:
                    rack(wing - side * 4.333, floor, 7.1, int(wing > 0))
                bays += 1 + int(floor_index == 0)
                continue
            for bay in (0, 2):
                mannequin(wing - 4.333 + bay * 4.333, floor, 7.1,
                          (7, 22, 24)[(floor_index + bay) % 3], (floor_index + bay) % 2 == 0)
            rack(wing, floor, 7.1, floor_index)
            bays += 3
    return dict(bays=bays, mannequins=6 if varied else 14, racks=2 if varied else 7, vertices=len(vertices) - start_vertices,
                triangles=len(faces) - start_faces)
