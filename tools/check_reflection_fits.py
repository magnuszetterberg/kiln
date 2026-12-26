#!/usr/bin/env python3
"""Compares the formulas for the reflected share of light in brdf.glsl and finish.glsl with numeric
integrals, and prints their largest error. Needs numpy."""

import numpy as np

N_DOT_V = np.array([0.035, 0.05, 0.08, 0.12, 0.17, 0.23, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0])


def ggx(roughness, n_dot_v, steps=300):
    """Shares for f0 * x + y, sampled by the normals of GGX with height-correlated Smith visibility."""
    a2 = max(roughness * roughness, 0.002) ** 2
    u = (np.arange(steps) + 0.5) / steps
    u, angle = np.meshgrid(u, u * np.pi)
    cosine = np.sqrt((1 - u) / (1 + (a2 - 1) * u))
    sine = np.sqrt(np.maximum(1 - cosine * cosine, 0))
    view = np.array([np.sqrt(1 - n_dot_v**2), 0, n_dot_v])
    v_dot_h = view[0] * sine * np.cos(angle) + view[2] * cosine
    n_dot_l = 2 * v_dot_h * cosine - n_dot_v
    lit = (n_dot_l > 0) & (v_dot_h > 0)
    n_dot_l, v_dot_h = np.where(lit, n_dot_l, 1), np.where(lit, v_dot_h, 1)
    visibility = 0.5 / (n_dot_l * np.sqrt(n_dot_v**2 * (1 - a2) + a2) + n_dot_v * np.sqrt(n_dot_l**2 * (1 - a2) + a2))
    weight = np.where(lit, visibility * n_dot_l * 4 * v_dot_h / cosine, 0)
    edge = (1 - v_dot_h) ** 5
    return (weight * (1 - edge)).mean(), (weight * edge).mean()


def ggx_fit(roughness, n):
    """specular_albedo_terms in brdf.glsl"""
    a = max(roughness * roughness, 0.002)
    lost = a * (0.1097 + 0.0189 * a + n * (0.3041 + 1.4887 * a - 0.3616 * n)) / (1.4621 * a + n * (0.165 + 0.5213 * n))
    edge = np.exp(-0.0154 - 0.9676 * roughness - 5.4486 * a + n * (-3.8195 + 23.0242 * a - n * (6.8208 + 28.7224 * a)))
    total = np.clip(1 - lost, 0, 1)
    return max(total - edge, 0), min(edge, total)


def sheen(roughness, n_dot_v, steps=500):
    middle = (np.arange(steps) + 0.5) / steps
    slope, angle = np.meshgrid(middle * np.pi / 2, middle * np.pi)
    light = np.stack([np.sin(slope) * np.cos(angle), np.sin(slope) * np.sin(angle), np.cos(slope)])
    half = light + np.array([np.sqrt(1 - n_dot_v**2), 0, n_dot_v]).reshape(3, 1, 1)
    half /= np.linalg.norm(half, axis=0)
    sine = np.sqrt(np.clip(1 - half[2] ** 2, 0, 1))
    value = (2 + 1 / roughness) * sine ** (1 / roughness) / (2 * np.pi) / (4 * (light[2] + n_dot_v - light[2] * n_dot_v))
    return 2 * (value * light[2] * np.sin(slope)).sum() * (np.pi / 2 / steps) * (np.pi / steps)


def sheen_fit(a, n):
    """sheen_albedo in finish.glsl"""
    root = np.sqrt(n)
    return min(np.exp(-0.25565 - 0.46325 * n - 0.25669 * n * n + (0.07869 - 0.04085 * n - 0.27601 * n * n) / a
                      - 0.22433 * a + 0.4652 * n * a - 0.87838 * root - 0.09535 * root / a), 1)


pairs = [(ggx(r, n), ggx_fit(r, n)) for r in np.linspace(0, 1, 21) for n in N_DOT_V]
print("GGX, all light:", round(max(abs(sum(a) - sum(b)) for a, b in pairs), 4))
print("GGX, edges:", round(max(abs(a[1] - b[1]) for a, b in pairs), 4))
print("Sheen:", round(max(abs(sheen(r, n) - sheen_fit(r, n)) for r in np.linspace(0.15, 1, 12) for n in N_DOT_V), 4))
