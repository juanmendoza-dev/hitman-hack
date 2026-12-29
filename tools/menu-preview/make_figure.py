"""Models the menu's mannequin and writes it as a C++ table: Mods/AimAssist/Src/MenuFigureMesh.h.

    python make_figure.py [triangles]

The figure is our own: a faceless shop mannequin in a suit, built here from simple shapes. Nothing comes from the game.
Needs numpy. Metres, Z up, the figure faces +Y, its left hand is at -X.

Each part is a distance function. The surface of all of them together is meshed on a grid, so nothing hidden inside is
left over, and then simplified. Edges between two materials are kept.
"""
import heapq
import sys
from pathlib import Path

import numpy as np

CELL = 0.0075
OUTPUT = Path(__file__).resolve().parents[2] / "Mods/AimAssist/Src/MenuFigureMesh.h"
MATERIALS = ["Skin", "Jacket", "Lapel", "Shirt", "Tie", "Trousers", "Shoes"]
SKIN, JACKET, LAPEL, SHIRT, TIE, TROUSERS, SHOES = range(len(MATERIALS))

# The joints of the ESP skeleton (SkeletonJoint in BoneRead.h), where they are in this figure.
JOINTS = {
    "Pelvis": (0, 0, 0.97), "Chest": (0, -0.01, 1.36), "Neck": (0, -0.012, 1.545), "Head": (0, 0.005, 1.72),
    "LeftUpperArm": (-0.196, -0.008, 1.475), "LeftForearm": (-0.253, -0.022, 1.205), "LeftHand": (-0.291, 0.036, 0.945),
    "RightUpperArm": (0.196, -0.008, 1.475), "RightForearm": (0.253, -0.022, 1.205), "RightHand": (0.291, 0.036, 0.945),
    "LeftThigh": (-0.094, 0, 0.93), "LeftCalf": (-0.112, 0.008, 0.52), "LeftFoot": (-0.122, -0.015, 0.09),
    "RightThigh": (0.094, 0, 0.93), "RightCalf": (0.112, 0.008, 0.52), "RightFoot": (0.122, -0.015, 0.09),
}


# ---- Shapes ----

def length(v):
    return np.sqrt(np.sum(v * v, axis=-1))


def smooth_min(a, b, k):
    h = np.clip(0.5 + 0.5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def ellipsoid(p, center, radii):
    q = (p - np.array(center)) / np.array(radii)
    k0 = length(q)
    k1 = length(q / np.array(radii))
    return np.where(k0 < 1e-6, -min(radii), k0 * (k0 - 1) / np.maximum(k1, 1e-9))


def cone(p, a, b, ra, rb, flat=1.0):
    """A capsule from a to b whose radius goes from ra to rb. flat < 1 makes it thinner front to back."""
    a, b = np.array(a, float), np.array(b, float)
    scale = np.array([1, 1 / flat, 1])
    pa, ba = (p - a) * scale, (b - a) * scale
    h = np.clip(np.sum(pa * ba, axis=-1) / np.dot(ba, ba), 0, 1)
    return (length(pa - ba * h[..., None]) - (ra + (rb - ra) * h)) * (flat if flat < 1 else 1)


def loft(p, table, power=2.0):
    """Stacked ovals. Rows: height, half width, half depth, centre x, centre y."""
    t = np.array(table, float)
    z = p[..., 2]
    a, b, cx, cy = (smooth_interp(z, t[:, 0], t[:, i]) for i in range(1, 5))
    q = (np.abs((p[..., 0] - cx) / a) ** power + np.abs((p[..., 1] - cy) / b) ** power) ** (1 / power)
    side = (q - 1) * np.minimum(a, b)
    return np.maximum(side, np.maximum(t[0, 0] - z, z - t[-1, 0]))


def smooth_interp(x, xs, ys):
    """Cubic through the table (Catmull-Rom), flat outside it."""
    x = np.clip(x, xs[0], xs[-1])
    i = np.clip(np.searchsorted(xs, x, side="right") - 1, 0, len(xs) - 2)
    slopes = np.gradient(ys, xs)
    h = xs[i + 1] - xs[i]
    t = (x - xs[i]) / h
    return ((2 * t ** 3 - 3 * t ** 2 + 1) * ys[i] + (t ** 3 - 2 * t ** 2 + t) * h * slopes[i]
            + (-2 * t ** 3 + 3 * t ** 2) * ys[i + 1] + (t ** 3 - t ** 2) * h * slopes[i + 1])


def mirrored(p):
    """Both sides at once: everything is modelled at +X."""
    q = p.copy()
    q[..., 0] = np.abs(q[..., 0])
    return q


def between(value, low, high):
    return np.maximum(low - value, value - high)


# ---- The figure ----

TORSO = [
    (0.845, 0.192, 0.132, 0, -0.006), (0.92, 0.194, 0.134, 0, -0.008), (1.02, 0.182, 0.122, 0, -0.004),
    (1.12, 0.168, 0.110, 0, 0.000), (1.22, 0.178, 0.116, 0, 0.002), (1.32, 0.197, 0.127, 0, 0.002),
    (1.41, 0.207, 0.127, 0, -0.002), (1.47, 0.203, 0.112, 0, -0.008), (1.515, 0.170, 0.090, 0, -0.014),
    (1.55, 0.112, 0.074, 0, -0.017), (1.575, 0.066, 0.062, 0, -0.018),
]


def torso(p):
    return loft(p, TORSO, 2.35)


def opening(z):
    """Half the width of the jacket's opening at the chest, closed at the button."""
    return np.interp(z, [1.150, 1.30, 1.44, 1.53, 1.60], [0.0, 0.037, 0.057, 0.062, 0.062])


def jacket(p):
    m = mirrored(p)
    x, y, z = m[..., 0], p[..., 1], p[..., 2]
    sleeve = smooth_min(cone(m, (0.188, -0.008, 1.466), (0.250, -0.022, 1.205), 0.067, 0.052),
                        cone(m, (0.250, -0.022, 1.205), (0.287, 0.028, 0.980), 0.052, 0.0405), 0.035)
    # Cut off across the wrist.
    along = np.array([0.029, 0.050, -0.225])
    sleeve = np.maximum(sleeve, np.sum((m - np.array([0.287, 0.028, 0.968])) * along, axis=-1) / np.linalg.norm(along))
    body = smooth_min(torso(p), sleeve, 0.045)
    chest = np.maximum(x - opening(z), 1.150 - z)
    tails = np.maximum(x - np.interp(z, [0.80, 1.06], [0.060, 0.0]), z - 1.06)
    cut = np.maximum(np.minimum(chest, tails), -y)
    vent = np.maximum(np.maximum(x - 0.004, z - 1.00), y)
    return np.maximum(np.maximum(body, -cut), -vent)


def lapel(p):
    x, z = np.abs(p[..., 0]), p[..., 2]
    inner = opening(z) - 0.002
    # Widest at the notch, which is a step wide enough for the grid to see.
    outer = opening(z) + np.interp(z, [1.150, 1.24, 1.408, 1.428, 1.450, 1.53, 1.56],
                                   [0.006, 0.034, 0.064, 0.038, 0.056, 0.030, 0.014])
    region = np.maximum(np.maximum(inner - x, x - outer), np.maximum(between(z, 1.150, 1.555), -p[..., 1]))
    return np.maximum(torso(p) - 0.0075, region)


def shirt(p):
    m = mirrored(p)
    chest = np.maximum(torso(p) + 0.014, np.maximum(1.12 - p[..., 2], -p[..., 1]))
    # The collar stands around the neck, lower at the front, open in the middle.
    lean = p[..., 2] + 0.22 * (p[..., 1] + 0.012)
    ring = loft(np.stack([p[..., 0], p[..., 1], lean], -1),
                [(1.535, 0.074, 0.076, 0, -0.012), (1.565, 0.069, 0.071, 0, -0.010), (1.597, 0.064, 0.066, 0, -0.008)])
    cuff = cone(m, (0.287, 0.028, 0.980), (0.2895, 0.0325, 0.958), 0.0345, 0.0335)
    return np.minimum(np.minimum(chest, ring), cuff)


def tie(p):
    x, y, z = np.abs(p[..., 0]), p[..., 1], p[..., 2]
    width = np.interp(z, [1.12, 1.22, 1.50, 1.512, 1.545, 1.55], [0.030, 0.029, 0.016, 0.0165, 0.023, 0.023])
    blade = np.maximum(torso(p) + 0.006, np.maximum(x - width, np.maximum(between(z, 1.12, 1.53), -y)))
    knot = ellipsoid(p, (0, 0.070, 1.531), (0.023, 0.017, 0.022))
    return np.minimum(blade, knot)


def trousers(p):
    m = mirrored(p)
    leg = loft(m, [
        (0.055, 0.058, 0.078, 0.121, -0.004), (0.20, 0.060, 0.073, 0.119, -0.010), (0.36, 0.064, 0.074, 0.116, -0.012),
        (0.52, 0.068, 0.076, 0.111, 0.004), (0.70, 0.081, 0.090, 0.101, 0.000), (0.84, 0.093, 0.104, 0.092, -0.006),
        (0.97, 0.098, 0.112, 0.082, -0.008),
    ], 2.15)
    hips = loft(p, [(0.845, 0.165, 0.108, 0, -0.008), (0.90, 0.176, 0.116, 0, -0.008), (1.05, 0.160, 0.105, 0, -0.004)], 2.3)
    # Never through the jacket.
    return np.maximum(smooth_min(leg, hips, 0.05), np.where(p[..., 2] > 0.86, torso(p) + 0.012, -1))


def shoes(p):
    m = mirrored(p) - np.array([0.122, 0, 0])
    angle = np.radians(9)
    x = m[..., 0] * np.cos(angle) - m[..., 1] * np.sin(angle)
    y = m[..., 0] * np.sin(angle) + m[..., 1] * np.cos(angle)
    z = m[..., 2]
    q = np.stack([x, z, y], -1)
    upper = loft(q, [(-0.092, 0.020, 0.030, 0, 0.026), (-0.080, 0.034, 0.052, 0, 0.034), (-0.03, 0.040, 0.066, 0, 0.034),
                     (0.05, 0.044, 0.056, 0, 0.026), (0.12, 0.047, 0.042, 0.002, 0.018), (0.17, 0.040, 0.034, 0.003, 0.014),
                     (0.198, 0.018, 0.022, 0.003, 0.014)], 2.5)
    return np.maximum(upper, 0.0 - z)


def skin(p):
    m = mirrored(p)
    head = ellipsoid(p, (0, -0.010, 1.757), (0.0765, 0.0965, 0.095))
    head = smooth_min(head, ellipsoid(p, (0, 0.022, 1.695), (0.0605, 0.070, 0.078)), 0.035)
    head = smooth_min(head, ellipsoid(p, (0, 0.052, 1.640), (0.029, 0.030, 0.024)), 0.040)
    head = smooth_min(head, cone(p, (0, 0.079, 1.752), (0, 0.098, 1.708), 0.0075, 0.0125), 0.022)  # nose
    head = smooth_min(head, cone(m, (0, 0.080, 1.766), (0.040, 0.066, 1.768), 0.010, 0.008), 0.018)  # brow
    head = smooth_min(head, cone(m, (0, 0.082, 1.667), (0.014, 0.079, 1.666), 0.007, 0.004), 0.014)  # mouth
    ear = ellipsoid(m, (0.0785, -0.012, 1.718), (0.0095, 0.021, 0.031))
    head = smooth_min(head, ear, 0.008)
    neck = cone(p, (0, -0.016, 1.50), (0, -0.010, 1.66), 0.060, 0.0545)
    body = smooth_min(head, neck, 0.022)

    palm = cone(m, (0.2905, 0.036, 0.935), (0.293, 0.051, 0.880), 0.0265, 0.034, 1.0)
    # Thin from the palm to the back of the hand, which is X with the arm hanging.
    flat = np.maximum(palm, np.abs(m[..., 0] - 0.292) - 0.0155)
    hand = smooth_min(flat, cone(m, (0.2895, 0.034, 0.965), (0.291, 0.040, 0.925), 0.0255, 0.022), 0.02)

    for i, (offset, reach) in enumerate([(0.026, 0.070), (0.009, 0.080), (-0.008, 0.076), (-0.024, 0.060)]):
        root = (0.293, 0.051 + offset * 1.02, 0.872 + abs(i - 1) * 0.003)
        middle = (0.291, root[1] + 0.006, root[2] - reach * 0.55)
        tip = (0.279, root[1] + 0.006, root[2] - reach)
        finger = np.minimum(cone(m, root, middle, 0.0100, 0.0088), cone(m, middle, tip, 0.0088, 0.0072))
        hand = smooth_min(hand, finger, 0.006)

    thumb = smooth_min(cone(m, (0.284, 0.062, 0.915), (0.276, 0.092, 0.875), 0.0130, 0.0105),
                       cone(m, (0.276, 0.092, 0.875), (0.272, 0.096, 0.846), 0.0105, 0.0080), 0.006)
    return np.minimum(body, smooth_min(hand, thumb, 0.012))


PARTS = [(SKIN, skin), (JACKET, jacket), (LAPEL, lapel), (SHIRT, shirt), (TIE, tie), (TROUSERS, trousers), (SHOES, shoes)]


def distances(p):
    return np.stack([part(p) for _, part in PARTS], -1)


def field(p):
    return distances(p).min(-1)


def gradient(function, p, step=0.0008):
    axes = np.eye(3) * step
    return np.stack([function(p + a) - function(p - a) for a in axes], -1) / (2 * step)


# ---- Meshing ----

def mesh():
    # Half the body: the first layer of cells lies across the middle, its vertices are put on X = 0.
    low, high = np.array([-CELL / 2, -0.17, -0.02]), np.array([0.40, 0.24, 1.88])
    counts = np.ceil((high - low) / CELL).astype(int) + 1
    axes = [low[i] + CELL * np.arange(counts[i]) for i in range(3)]
    values = np.empty(counts)

    for i, x in enumerate(axes[0]):
        y, z = np.meshgrid(axes[1], axes[2], indexing="ij")
        values[i] = field(np.stack([np.full_like(y, x), y, z], -1))

    inside = values < 0
    corners = [(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)]
    total = sum(inside[i:counts[0] - 1 + i, j:counts[1] - 1 + j, k:counts[2] - 1 + k].astype(int) for i, j, k in corners)
    cells = (total > 0) & (total < 8)
    index = np.full(cells.shape, -1)
    where = np.argwhere(cells)
    index[cells] = np.arange(len(where))

    sums, hits = np.zeros((len(where), 3)), np.zeros(len(where))

    for axis in range(3):
        step = np.eye(3, dtype=int)[axis]
        for a in (0, 1):
            for b in (0, 1):
                corner = np.insert([a, b], axis, 0)
                start = where + corner
                end = start + step
                va, vb = values[tuple(start.T)], values[tuple(end.T)]
                crossing = (va < 0) != (vb < 0)
                t = np.where(crossing, va / np.where(va == vb, 1, va - vb), 0)
                points = low + CELL * (start + step * t[:, None])
                sums[crossing] += points[crossing]
                hits[crossing] += 1

    vertices = sums / hits[:, None]
    faces = []

    for axis in range(3):
        u, v = (axis + 1) % 3, (axis + 2) % 3
        a = inside
        b = np.roll(inside, -1, axis)
        edge = a != b
        cut = [slice(1, -1)] * 3
        cut[axis] = slice(0, -1)
        mask = np.zeros_like(edge)
        mask[tuple(cut)] = edge[tuple(cut)]
        at = np.argwhere(mask)
        du, dv = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[v]
        quad = np.stack([index[tuple((at - du * i - dv * j).T)] for i, j in ((0, 0), (1, 0), (1, 1), (0, 1))], -1)
        assert (quad >= 0).all()
        outward = inside[tuple(at.T)]
        quad = np.where(outward[:, None], quad, quad[:, ::-1])
        faces += [quad[:, [0, 1, 2]], quad[:, [0, 2, 3]]]

    faces = np.concatenate(faces)

    middle = where[:, 0] == 0
    vertices[middle, 0] = 0

    for _ in range(4):
        g = gradient(field, vertices)
        g[middle, 0] = 0
        vertices -= np.clip(field(vertices)[:, None] * g / np.maximum(np.sum(g * g, -1, keepdims=True), 0.2), -CELL, CELL)

    vertices = snap_to_seams(vertices, faces)
    vertices[middle, 0] = 0
    return vertices, faces


def snap_to_seams(vertices, faces):
    """Moves the vertices next to a change of material onto the line where the two parts meet."""
    material = distances(vertices).argmin(-1)
    mixed = np.zeros(len(vertices), bool)
    f = material[faces]
    mixed[faces[(f != f[:, [0]]).any(-1)]] = True
    ids = np.flatnonzero(mixed)
    p = vertices[ids]
    start = p.copy()
    pair = np.argsort(distances(p), -1)[:, :2]
    rows = np.arange(len(ids))

    for _ in range(6):
        d = distances(p)
        g = gradient(distances_transposed, p)
        ga, gb = g[pair[:, 0], rows], g[pair[:, 1], rows]
        fa, fb = d[rows, pair[:, 0]], d[rows, pair[:, 1]]
        aa, bb, ab = (np.sum(m * n, -1) for m, n in ((ga, ga), (gb, gb), (ga, gb)))
        det = aa * bb - ab * ab
        good = det > 0.05
        s = np.where(good, (bb * fa - ab * fb) / np.where(good, det, 1), 0)
        t = np.where(good, (aa * fb - ab * fa) / np.where(good, det, 1), 0)
        p = p - np.clip(s[:, None] * ga + t[:, None] * gb, -CELL / 2, CELL / 2)

    near = (length(p - start) < CELL * 1.2) & (np.abs(field(p)) < 0.001)
    vertices = vertices.copy()
    vertices[ids[near]] = p[near]
    return vertices


def distances_transposed(p):
    return np.moveaxis(distances(p), -1, 0)


# ---- Simplifying: quadric error, edges between materials held in place ----

def face_materials(vertices, faces):
    center = vertices[faces].mean(1)
    return distances(center).argmin(-1)


def plane_quadric(a, b, c, d, w):
    return (a * a * w, a * b * w, a * c * w, a * d * w, b * b * w, b * c * w, b * d * w, c * c * w, c * d * w, d * d * w)


def quadric_error(q, x, y, z):
    return (q[0] * x * x + q[4] * y * y + q[7] * z * z + q[9]
            + 2 * (q[1] * x * y + q[2] * x * z + q[3] * x + q[5] * y * z + q[6] * y + q[8] * z))


def quadric_minimum(q):
    """The point with the least error, None where the surface is too flat to have one."""
    a, b, c, d, e, f, g, h, i, _ = q
    m0, m1, m2 = e * h - f * f, c * f - b * h, b * f - c * e
    det = a * m0 + b * m1 + c * m2
    if abs(det) < 1e-5 * (a + e + h) ** 3:
        return None
    m3, m4, m5 = a * h - c * c, b * c - a * f, a * e - b * b
    return (-(m0 * d + m1 * g + m2 * i) / det, -(m1 * d + m3 * g + m4 * i) / det, -(m2 * d + m4 * g + m5 * i) / det)


def cross(a, b, c):
    ux, uy, uz, vx, vy, vz = b[0] - a[0], b[1] - a[1], b[2] - a[2], c[0] - a[0], c[1] - a[1], c[2] - a[2]
    return uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx


def simplify(vertices, faces, material, target):
    # Plain Python numbers: far faster than numpy on single points.
    v = [tuple(map(float, x)) for x in vertices]
    f = [tuple(map(int, x)) for x in faces]
    middle = [x[0] == 0 for x in v]
    around = [set() for _ in v]

    for i, face in enumerate(f):
        for a in face:
            around[a].add(i)

    p = vertices[faces]
    normal = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    area = length(normal)
    normal /= np.maximum(area[:, None], 1e-12)
    # Head and hands get more of the triangles than the plain cloth.
    weight = area * np.array([5.0, 1.0, 1.5, 1.2, 1.2, 0.9, 1.3])[material]
    q = [(0.0,) * 10 for _ in v]

    def add(at, k):
        q[at] = tuple(map(sum, zip(q[at], k)))

    for face, n, w in zip(f, normal.tolist(), weight.tolist()):
        o = v[face[0]]
        k = plane_quadric(*n, -(n[0] * o[0] + n[1] * o[1] + n[2] * o[2]), w)
        for a in face:
            add(a, k)

    edges = {}

    for i, face in enumerate(f):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edges.setdefault((min(face[a], face[b]), max(face[a], face[b])), []).append(i)

    # A wall through every edge that has to keep its line: between two materials, and down the middle of the body.
    for (a, b), sides in edges.items():
        if len({material[i] for i in sides}) > 1 or len(sides) == 1:
            direction = np.subtract(v[b], v[a])
            for i in sides:
                n = np.cross(direction, normal[i])
                size = np.linalg.norm(n)
                if size > 1e-12:
                    n = (n / size).tolist()
                    k = plane_quadric(*n, -sum(x * y for x, y in zip(n, v[a])), float(np.dot(direction, direction)) * 12)
                    add(a, k)
                    add(b, k)

    version = [0] * len(v)
    heap = []

    def push(a, b):
        k = tuple(map(sum, zip(q[a], q[b])))
        pa, pb = v[a], v[b]
        half = tuple((x + y) / 2 for x, y in zip(pa, pb))
        span = sum((x - y) ** 2 for x, y in zip(pa, pb))

        if middle[a] != middle[b]:
            options = [pa if middle[a] else pb]
        else:
            options = [pa, pb, half]
            best = quadric_minimum(k)
            if best and sum((x - y) ** 2 for x, y in zip(best, half)) < 2.25 * span:
                options.append((0.0, *best[1:]) if middle[a] else best)

        error, place = min((quadric_error(k, *o), o) for o in options)
        # A little per length keeps flat areas from collapsing into slivers.
        heapq.heappush(heap, (error + 1e-9 * span, a, b, version[a], version[b], place))

    for a, b in edges:
        push(a, b)

    alive = len(f)
    dead = [False] * len(f)

    while alive > target and heap:
        _, a, b, va, vb, place = heapq.heappop(heap)
        if version[a] != va or version[b] != vb:
            continue
        shared = around[a] & around[b]
        if middle[a] and middle[b] and len(shared) != 1:
            continue
        ring_a = {x for i in around[a] for x in f[i]}
        ring_b = {x for i in around[b] for x in f[i]}
        if len((ring_a & ring_b) - {a, b}) != len(shared):
            continue

        flips = False
        for i in (around[a] | around[b]) - shared:
            n0 = cross(*(v[x] for x in f[i]))
            n1 = cross(*(place if x in (a, b) else v[x] for x in f[i]))
            l0, l1 = (n[0] * n[0] + n[1] * n[1] + n[2] * n[2] for n in (n0, n1))
            if l1 < 1e-18 or n0[0] * n1[0] + n0[1] * n1[1] + n0[2] * n1[2] < 0.35 * (l0 * l1) ** 0.5:
                flips = True
                break
        if flips:
            continue

        for i in shared:
            dead[i] = True
            alive -= 1
            for x in f[i]:
                around[x].discard(i)
        for i in list(around[b]):
            f[i] = tuple(a if x == b else x for x in f[i])
            around[a].add(i)
        around[b].clear()
        v[a] = place
        middle[a] = middle[a] or middle[b]
        q[a] = tuple(map(sum, zip(q[a], q[b])))
        version[a] += 1
        version[b] = -1
        for x in {x for i in around[a] for x in f[i]} - {a}:
            push(a, x)

    kept = [i for i in range(len(f)) if not dead[i]]
    return np.array(v), np.array([f[i] for i in kept]), material[kept]


def with_other_half(vertices, faces, material):
    middle = vertices[:, 0] == 0
    twin = np.where(middle, np.arange(len(vertices)), np.arange(len(vertices)) + len(vertices))
    other = twin[faces][:, ::-1]
    return np.concatenate([vertices, vertices * [-1, 1, 1]]), np.concatenate([faces, other]), np.concatenate([material] * 2)


# ---- Writing ----

def fitted(points):
    """Slimmer below the neck, and 1.78 m tall: just inside the ESP's 1.8 m box."""
    points = np.array(points, float)
    points[..., 0] *= np.interp(points[..., 2], [1.50, 1.62], [0.91, 1.0])
    return points * (1.78 / 1.852)



def split_by_material(vertices, faces, material):
    """One vertex per material it belongs to, with that part's own normal, so colours and creases stay sharp."""
    table, points, owners, out = {}, [], [], []

    for face, m in zip(faces, material):
        row = []
        for x in face:
            if (x, m) not in table:
                table[x, m] = len(points)
                points.append(vertices[x])
                owners.append(m)
            row.append(table[x, m])
        out.append(row)

    points, owners, out = np.array(points), np.array(owners), np.array(out)
    normals = np.zeros_like(points)

    for m, part in PARTS:
        ids = owners == m
        if ids.any():
            normals[ids] = gradient(part, points[ids], 0.004)

    # Where a part's own surface has a hard edge, the faces around the vertex know better.
    p = points[out]
    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    average = np.zeros_like(points)
    for c in range(3):
        np.add.at(average, out[:, c], n)
    average /= np.maximum(length(average)[:, None], 1e-12)
    normals /= np.maximum(length(normals)[:, None], 1e-12)
    normals = np.where((np.sum(normals * average, -1) < 0.7)[:, None], average, normals)
    return points, normals, owners, out


def openness(points, normals):
    """How much light gets to each vertex, 0 to 1: the nearer the rest of the body is, the darker."""
    blocked = np.zeros(len(points))

    for reach, share in ((0.012, 0.25), (0.03, 0.3), (0.06, 0.25), (0.11, 0.2)):
        blocked += share * np.clip(1 - field(points + normals * reach) / reach, 0, 1)

    return np.clip(1 - blocked, 0, 1)


def neighbours(points, faces):
    """The triangle across each edge, by position: vertices are doubled where materials meet."""
    _, same = np.unique(np.round(points * 1e6).astype(np.int64), axis=0, return_inverse=True)
    edges, table = {}, np.full(faces.shape, 0xFFFF)

    for i, face in enumerate(same.reshape(-1)[faces]):
        for c in range(3):
            a, b = face[c], face[(c + 1) % 3]
            if (b, a) in edges:
                j, d = edges.pop((b, a))
                table[i, c], table[j, d] = j, i
            else:
                edges[a, b] = (i, c)

    return table


def write(points, normals, owners, faces):
    # Neighbouring triangles close together in the list.
    order = np.lexsort((points[faces].mean(1)[:, 0], points[faces].mean(1)[:, 2]))
    faces = faces[order]
    lines = [
        "// Written by tools/menu-preview/make_figure.py. Don't edit by hand.",
        "#pragma once", "", "#include <cstdint>", "",
        "// The menu's mannequin: our own model, nothing from the game. Millimetres, Z up, facing +Y, its left at -X.",
        "namespace Menu::FigureMesh {",
        "    struct Vertex {", "        int16_t m_Position[3];", "        int8_t m_Normal[3]; // times 127",
        "        uint8_t m_Material;", "        uint8_t m_Open; // 255: nothing near it takes its light", "    };", "",
        f"    enum Material : uint8_t {{ {', '.join(MATERIALS)}, MaterialCount }};", "",
        f"    constexpr int c_VertexCount = {len(points)};", f"    constexpr int c_TriangleCount = {len(faces)};", "",
    ]

    def table(head, rows, per_line):
        lines.append(head)
        for i in range(0, len(rows), per_line):
            lines.append("        " + " ".join(rows[i:i + per_line]))
        lines.extend(["    };", ""])

    mm, n127 = np.round(fitted(points) * 1000).astype(int), np.round(normals * 127).astype(int)
    light = np.round(openness(points, normals) * 255).astype(int)
    table("    constexpr Vertex c_Vertices[c_VertexCount] = {",
          [f"{{ {{ {a}, {b}, {c} }}, {{ {x}, {y}, {z} }}, {m}, {o} }},"
           for (a, b, c), (x, y, z), m, o in zip(mm, n127, owners, light)], 4)
    table("    constexpr uint16_t c_Triangles[c_TriangleCount][3] = {", [f"{{ {a}, {b}, {c} }}," for a, b, c in faces], 10)
    lines.append("    // The triangle on the other side of each edge (0-1, 1-2, 2-0).")
    table("    constexpr uint16_t c_Neighbours[c_TriangleCount][3] = {",
          [f"{{ {a}, {b}, {c} }}," for a, b, c in neighbours(points, faces)], 10)
    lines.append("    // The ESP skeleton's joints, in the order of SkeletonJoint (BoneRead.h).")
    lines.append(f"    enum Joint : uint8_t {{ {', '.join(JOINTS)}, JointCount }};")
    lines.append("")
    table("    constexpr int16_t c_Joints[JointCount][3] = {",
          [f"{{ {', '.join(str(round(c * 1000)) for c in j)} }}," for j in fitted(list(JOINTS.values()))], 4)
    lines[-1] = "}"
    OUTPUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def main():
    target = int(sys.argv[1]) if len(sys.argv) > 1 else 5000
    vertices, faces = mesh()
    material = face_materials(vertices, faces)
    print(f"meshed: {len(vertices)} vertices, {len(faces)} triangles in one half")
    vertices, faces, material = with_other_half(*simplify(vertices, faces, material, target // 2))
    points, normals, owners, faces = split_by_material(vertices, faces, material)
    assert len(points) < 65536
    write(points, normals, owners, faces)
    print(f"{OUTPUT.name}: {len(points)} vertices, {len(faces)} triangles")


if __name__ == "__main__":
    main()
