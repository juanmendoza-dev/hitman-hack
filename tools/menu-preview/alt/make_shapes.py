"""Writes MenuAltShapes.h: flat outlines of the menu's own mannequin (MenuFigureMesh.h), nothing from the game.

Run: python make_shapes.py [picture.png]      needs numpy and opencv
"""
import re
import sys
from pathlib import Path

import cv2
import numpy as np

HERE = Path(__file__).resolve().parent
MESH = HERE.parents[2] / "Mods/AimAssist/Src/MenuFigureMesh.h"
OUTPUT = HERE / "MenuAltShapes.h"
SCALE = 0.5  # picture pixels per millimetre
MARGIN = 20
HEAD = 1540  # millimetres; the skull and jaw are above it, the neck below


def read_mesh():
    text = MESH.read_text(encoding="utf-8")

    def block(name):
        return re.search(name + r"\[.*?= \{\n(.*?)\n    \};", text, re.S).group(1)

    vertex = re.compile(r"\{ \{ (-?\d+), (-?\d+), (-?\d+) \}, \{ -?\d+, -?\d+, -?\d+ \}, (\d+), \d+ \}")
    vertices = np.array([[int(n) for n in m] for m in vertex.findall(block("c_Vertices"))])
    triples = re.compile(r"\{ (-?\d+), (-?\d+), (-?\d+) \}")
    triangles = np.array([[int(n) for n in m] for m in triples.findall(block("c_Triangles"))])
    joints = np.array([[int(n) for n in m] for m in triples.findall(block("c_Joints"))])
    return vertices[:, :3], vertices[:, 3], triangles, joints


def outline(points, triangles, tolerance):
    """The outer edge of the triangles seen flat, clockwise with y down as ImGui wants it. Millimetres."""
    low = points.min(0) - MARGIN
    size = ((points.max(0) + MARGIN - low) * SCALE).astype(int) + 1
    picture = np.zeros((size[1], size[0]), np.uint8)

    for triangle in triangles:
        cv2.fillConvexPoly(picture, np.round((points[triangle] - low) * SCALE).astype(np.int32), 255)

    contours, _ = cv2.findContours(picture, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    contour = cv2.approxPolyDP(max(contours, key=cv2.contourArea), tolerance * SCALE, True)[:, 0]
    contour = contour / SCALE + low

    if cv2.contourArea(contour.astype(np.float32), oriented=True) < 0:
        contour = contour[::-1]

    return np.round(contour).astype(int)


def main():
    vertices, material, triangles, joints = read_mesh()
    x, y, z = vertices.T
    front, side, top = np.stack([-x, -z], 1), np.stack([y, -z], 1), np.stack([x, -y], 1)
    is_skin = np.all((material[triangles] == 0) & (z[triangles] > 1400), axis=1)
    is_head = is_skin & np.all(z[triangles] > HEAD, axis=1)
    shapes = {
        "Front": outline(front, triangles, 4),
        "SideBody": outline(side, triangles[~is_skin], 3),
        "SideHead": outline(side, triangles[is_head], 2),
        "Top": outline(top, triangles, 3),
    }

    lines = [
        "// Written by tools/menu-preview/alt/make_shapes.py. Don't edit by hand.",
        "#pragma once", "", "#include <cstdint>", "",
        "// Flat outlines of the menu's own mannequin (MenuFigureMesh.h), clockwise. Millimetres, y down, the floor at 0.",
        "namespace MenuAlt::Shapes {", "    struct Point {", "        int16_t x, y;", "    };", "",
        "    // From the front. From the side it faces right, from above it faces up.",
    ]

    for name, points in shapes.items():
        lines.append(f"    constexpr Point c_{name}[] = {{")
        cells = [f"{{ {a}, {b} }}," for a, b in points]
        lines += ["        " + " ".join(cells[i:i + 8]) for i in range(0, len(cells), 8)]
        lines += ["    };", ""]
        print(f"{name}: {len(points)} points")

    lines.append("    // The ESP skeleton's joints from the front, in the order of SkeletonJoint (BoneRead.h).")
    lines.append(f"    constexpr Point c_Joints[] = {{")
    cells = [f"{{ {-a}, {-c} }}," for a, _, c in joints]
    lines += ["        " + " ".join(cells[i:i + 8]) for i in range(0, len(cells), 8)]
    lines += ["    };", "}"]
    OUTPUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

    if len(sys.argv) > 1:
        sheet = np.full((1000, 2400), 255, np.uint8)
        for i, points in enumerate(shapes.values()):
            cv2.fillPoly(sheet, [np.round(points * 0.5 + [300 + 600 * i, 950 if i < 3 else 500]).astype(np.int32)], 40)
        cv2.imwrite(sys.argv[1], sheet)


if __name__ == "__main__":
    main()
