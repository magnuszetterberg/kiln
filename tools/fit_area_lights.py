#!/usr/bin/env python3
"""Computes src/kiln/render/area_light_table.inc, which rectangular lights need for reflections.

The reflection of a light by a GGX surface has no formula for its integral over a rectangle. A
cosine lobe that is stretched by a matrix has one, and comes close to the reflection (Heitz et al.
2016, "Real-Time Polygonal-Light Shading with Linearly Transformed Cosines"). This finds the best
matrix for each roughness and viewing angle. Needs numpy, and takes about a minute.
"""

import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

SIZE = 32
SAMPLES = 24  # squared, for each of two sets
MIN_ALPHA = 0.002  # as in brdf.glsl
TARGET = Path(__file__).resolve().parent.parent / "src/kiln/render/area_light_table.inc"

_u = (np.arange(SAMPLES) + 0.5) / SAMPLES
U1, U2 = (grid.ravel() for grid in np.meshgrid(_u, _u))


def reflect_density(light, view, alpha):
    """GGX times the cosine toward the light, without Fresnel, and the density of ggx_directions."""
    cosine = light[2]
    half = light + view[:, None]
    half /= np.linalg.norm(half, axis=0)
    a2 = alpha * alpha
    n_h = np.clip(half[2], 0.0, 1.0)
    distribution = a2 / (np.pi * ((n_h * n_h) * (a2 - 1.0) + 1.0) ** 2)
    n_l, n_v = np.maximum(cosine, 1e-9), view[2]
    masking = 0.5 / (n_l * np.sqrt(n_v * n_v * (1 - a2) + a2) + n_v * np.sqrt(n_l * n_l * (1 - a2) + a2))
    v_h = np.maximum(np.abs(np.sum(view[:, None] * half, axis=0)), 1e-9)
    value = np.where(cosine > 0.0, distribution * masking * n_l, 0.0)
    return value, distribution * n_h / (4.0 * v_h)


def ggx_directions(view, alpha):
    radius = alpha * np.sqrt(U1 / (1.0 - U1))
    angle = 2.0 * np.pi * U2
    half = np.stack([radius * np.cos(angle), radius * np.sin(angle), np.ones_like(angle)])
    half /= np.linalg.norm(half, axis=0)
    return 2.0 * np.sum(view[:, None] * half, axis=0) * half - view[:, None]


COSINE = np.stack([np.sqrt(U1) * np.cos(2 * np.pi * U2), np.sqrt(U1) * np.sin(2 * np.pi * U2),
                   np.sqrt(1.0 - U1)])


def lobe_density(matrix, inverse, light):
    original = inverse @ light
    length = np.linalg.norm(original, axis=0)
    return np.maximum(original[2] / length, 0.0) / np.pi / (length**3 * abs(np.linalg.det(matrix)))


def make_matrix(basis, parameters, isotropic):
    x, y, skew = parameters
    x = max(x, 1e-7)
    y = x if isotropic else max(y, 1e-7)
    skew = 0.0 if isotropic else skew
    return basis @ np.array([[x, 0, skew], [0, y, 0], [0, 0, 1.0]])


def minimize(function, start, step):
    """Nelder and Mead's method."""
    points = [np.array(start, float)]
    for i in range(len(start)):
        moved = np.array(start, float)
        moved[i] += step
        points.append(moved)
    values = [function(point) for point in points]
    for _ in range(120):
        order = np.argsort(values)
        points = [points[i] for i in order]
        values = [values[i] for i in order]
        if abs(values[-1] - values[0]) < 1e-6 * (abs(values[0]) + 1e-12):
            break
        center = np.mean(points[:-1], axis=0)
        reflected = 2.0 * center - points[-1]
        value = function(reflected)
        if value < values[0]:
            expanded = 3.0 * center - 2.0 * points[-1]
            further = function(expanded)
            points[-1], values[-1] = (expanded, further) if further < value else (reflected, value)
        elif value < values[-2]:
            points[-1], values[-1] = reflected, value
        else:
            closer = 0.5 * (center + points[-1])
            value = function(closer)
            if value < values[-1]:
                points[-1], values[-1] = closer, value
            else:
                points = [points[0]] + [0.5 * (points[0] + point) for point in points[1:]]
                values = [values[0]] + [function(point) for point in points[1:]]
    return points[int(np.argmin(values))]


def fit_row(row):
    """All viewing angles for one roughness."""
    roughness = row / (SIZE - 1)
    alpha = max(roughness * roughness, MIN_ALPHA)
    guess = [alpha, alpha, 0.0]
    result = []
    for column in range(SIZE):
        cosine = max(1.0 - (column / (SIZE - 1)) ** 2, 0.01)
        view = np.array([np.sqrt(1.0 - cosine * cosine), 0.0, cosine])
        straight = column == 0
        samples = ggx_directions(view, alpha)
        value, density = reflect_density(samples, view, alpha)
        weight = np.where(density > 0, value / np.maximum(density, 1e-300), 0.0)
        total = np.mean(weight)
        average = np.mean(samples * weight, axis=1)
        average[1] = 0.0
        average /= np.linalg.norm(average)
        if straight:
            average = np.array([0.0, 0.0, 1.0])
        basis = np.stack([[average[2], 0.0, -average[0]], [0.0, 1.0, 0.0], average], axis=1)

        def error(parameters):
            matrix = make_matrix(basis, parameters, straight)
            inverse = np.linalg.inv(matrix)
            other = matrix @ COSINE
            other /= np.linalg.norm(other, axis=0)
            sum_ = 0.0
            for directions in (samples, other):
                wanted, density_ = reflect_density(directions, view, alpha)
                lobe = lobe_density(matrix, inverse, directions)
                sum_ += np.mean(np.abs(wanted / total - lobe) ** 3 / np.maximum(density_ + lobe, 1e-300))
            return sum_

        guess = list(minimize(error, guess, 0.05 * max(guess[0], 0.02)))
        guess = [max(guess[0], 1e-7), max(guess[1], 1e-7), guess[2]]
        if straight:
            guess = [guess[0], guess[0], 0.0]
        inverse = np.linalg.inv(make_matrix(basis, guess, straight))
        inverse /= inverse[1, 1]
        result.append((inverse[0, 0], inverse[0, 2], inverse[2, 0], inverse[2, 2]))
    return result


def main():
    with ProcessPoolExecutor() as pool:
        rows = list(pool.map(fit_row, range(SIZE)))
    lines = ["// Generated by tools/fit_area_lights.py. One row for each roughness, from 0 to 1. The",
             "// columns are sqrt(1 - cosine of the viewing angle), from 0 to 1."]
    for row in rows:
        for entry in row:
            lines.append("{" + ", ".join(f"{value:.6g}f" if "." in f"{value:.6g}" or "e" in f"{value:.6g}"
                                         else f"{value:.6g}.0f" for value in entry) + "},")
    TARGET.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
