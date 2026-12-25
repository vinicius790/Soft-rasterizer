#!/usr/bin/env python3
"""Generate deterministic, tileable example PBR maps (requires NumPy and Pillow)."""
from __future__ import annotations
import argparse
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


def periodic_noise(size: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    field = np.zeros((size, size), dtype=np.float32)
    amplitude = 1.0
    total = 0.0
    for period in (8, 16, 32, 64, 128, 256):
        grid = rng.random((period, period), dtype=np.float32)
        yy = (np.arange(size, dtype=np.float32) * period / size) % period
        xx = (np.arange(size, dtype=np.float32) * period / size) % period
        x0 = np.floor(xx).astype(np.int32); y0 = np.floor(yy).astype(np.int32)
        tx = (xx - x0)[None, :]; ty = (yy - y0)[:, None]
        a = grid[y0[:, None], x0[None, :]]
        b = grid[y0[:, None], (x0[None, :] + 1) % period]
        c = grid[(y0[:, None] + 1) % period, x0[None, :]]
        d = grid[(y0[:, None] + 1) % period, (x0[None, :] + 1) % period]
        sx = tx * tx * (3.0 - 2.0 * tx); sy = ty * ty * (3.0 - 2.0 * ty)
        field += (a * (1.0 - sx) + b * sx) * (1.0 - sy) * amplitude
        field += (c * (1.0 - sx) + d * sx) * sy * amplitude
        total += amplitude
        amplitude *= 0.5
    field /= total
    return np.clip(field, 0.0, 1.0)


def save_rgb(path: Path, array: np.ndarray, *, srgb: bool = False) -> None:
    values = np.clip(array, 0.0, 1.0)
    if srgb:
        values = np.where(values <= 0.0031308, values * 12.92,
                          1.055 * np.power(values, 1.0 / 2.4) - 0.055)
    pixels = np.clip(values * 255.0 + 0.5, 0, 255).astype(np.uint8)
    Image.fromarray(pixels, "RGB").save(path, format="PNG", optimize=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "assets/materials/rust_metal")
    parser.add_argument("--size", type=int, default=1024)
    args = parser.parse_args()
    if args.size < 64 or args.size > 4096 or args.size & (args.size - 1):
        parser.error("--size must be a power of two in [64,4096]")
    out = args.output if args.output.is_absolute() else ROOT / args.output
    out.mkdir(parents=True, exist_ok=True)
    size = args.size
    n = periodic_noise(size, 517)
    detail = periodic_noise(size, 911)
    pits = np.clip((n * 0.7 + detail * 0.3 - 0.58) * 3.6, 0.0, 1.0)
    ox = np.clip((detail * 0.75 + (1.0 - n) * 0.25 - 0.48) * 2.0, 0.0, 1.0)

    # Rusted iron albedo: dark iron with mottled, warm oxide deposits.
    rust = np.stack((0.22 + 0.40 * ox, 0.065 + 0.16 * ox, 0.025 + 0.07 * ox), axis=-1)
    iron = np.stack((0.16 + 0.12 * n, 0.18 + 0.13 * n, 0.19 + 0.15 * n), axis=-1)
    save_rgb(out / "base_color_srgb.png", np.clip(iron * (1.0 - ox[..., None]) + rust * ox[..., None], 0, 1), srgb=True)

    # Height-derived tangent-space normal map, encoded as non-color linear data.
    h = (n * 0.65 + detail * 0.35)
    dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 3.0
    dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 3.0
    normals = np.stack((-dx, -dy, np.ones_like(h)), axis=-1)
    normals /= np.maximum(np.linalg.norm(normals, axis=-1, keepdims=True), 1.0e-6)
    save_rgb(out / "normal_linear.png", normals * 0.5 + 0.5)

    # glTF-style packed channels: G=roughness and B=metallic; R reserved.
    roughness = np.clip(0.28 + 0.60 * detail + 0.12 * ox, 0.08, 0.98)
    metallic = np.clip(0.82 * (1.0 - ox) + 0.18 * n, 0.0, 1.0)
    mr = np.stack((np.zeros_like(n), roughness, metallic), axis=-1)
    save_rgb(out / "metallic_roughness_linear.png", mr)

    ao = np.clip(0.35 + 0.65 * (1.0 - pits), 0, 1)
    save_rgb(out / "occlusion_linear.png", np.repeat(ao[..., None], 3, axis=-1))

    glow = np.clip((ox - 0.83) * 1.5, 0, 1)
    emissive = np.stack((glow * 0.9, glow * 0.18, glow * 0.035), axis=-1)
    save_rgb(out / "emissive_srgb.png", emissive, srgb=True)
    print(f"Generated five {size}x{size} deterministic PBR maps in {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
