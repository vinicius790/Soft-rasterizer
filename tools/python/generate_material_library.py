#!/usr/bin/env python3
"""Create deterministic, tileable PBR material libraries for the sample renderer.

Requires Python 3.11+, NumPy and Pillow. Color textures are encoded as sRGB;
normal, metallic/roughness and occlusion textures are linear data maps.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]


def periodic_noise(size: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    field = np.zeros((size, size), dtype=np.float32)
    amplitude, total = 1.0, 0.0
    for period in (8, 16, 32, 64, 128, 256):
        grid = rng.random((period, period), dtype=np.float32)
        yy = (np.arange(size, dtype=np.float32) * period / size) % period
        xx = (np.arange(size, dtype=np.float32) * period / size) % period
        x0, y0 = np.floor(xx).astype(np.int32), np.floor(yy).astype(np.int32)
        tx = (xx - x0)[None, :]
        ty = (yy - y0)[:, None]
        a = grid[y0[:, None], x0[None, :]]
        b = grid[y0[:, None], (x0[None, :] + 1) % period]
        c = grid[(y0[:, None] + 1) % period, x0[None, :]]
        d = grid[(y0[:, None] + 1) % period, (x0[None, :] + 1) % period]
        sx, sy = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)
        field += (a * (1 - sx) + b * sx) * (1 - sy) * amplitude
        field += (c * (1 - sx) + d * sx) * sy * amplitude
        total += amplitude
        amplitude *= 0.5
    return np.clip(field / total, 0, 1)


def encode_srgb(linear: np.ndarray) -> np.ndarray:
    linear = np.clip(linear, 0.0, 1.0)
    return np.where(linear <= 0.0031308, linear * 12.92,
                    1.055 * np.power(linear, 1.0 / 2.4) - 0.055)


def save_rgb(path: Path, array: np.ndarray, *, srgb: bool) -> None:
    encoded = encode_srgb(array) if srgb else np.clip(array, 0.0, 1.0)
    pixels = np.clip(encoded * 255.0 + 0.5, 0, 255).astype(np.uint8)
    Image.fromarray(pixels, "RGB").save(path, format="PNG", optimize=True)


def normal_from_height(height: np.ndarray, strength: float = 3.0) -> np.ndarray:
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * strength
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * strength
    normal = np.stack((-dx, -dy, np.ones_like(height)), axis=-1)
    normal /= np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1.0e-6)
    return normal * 0.5 + 0.5


def write_material(root: Path, name: str, albedo: np.ndarray, height: np.ndarray,
                   roughness: np.ndarray, metallic: np.ndarray, ao: np.ndarray,
                   emissive: np.ndarray, strength: float) -> None:
    out = root / name
    out.mkdir(parents=True, exist_ok=True)
    save_rgb(out / "base_color_srgb.png", albedo, srgb=True)
    save_rgb(out / "normal_linear.png", normal_from_height(height, strength), srgb=False)
    packed = np.stack((np.zeros_like(roughness), roughness, metallic), axis=-1)
    save_rgb(out / "metallic_roughness_linear.png", packed, srgb=False)
    save_rgb(out / "occlusion_linear.png", np.repeat(ao[..., None], 3, axis=-1), srgb=False)
    save_rgb(out / "emissive_srgb.png", emissive, srgb=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "assets/materials")
    parser.add_argument("--size", type=int, default=1024)
    args = parser.parse_args()
    out_root = args.output if args.output.is_absolute() else ROOT / args.output
    size = args.size
    if size < 64 or size > 4096 or size & (size - 1):
        parser.error("--size must be a power of two in [64,4096]")

    broad = periodic_noise(size, 801)
    fine = periodic_noise(size, 2903)
    micro = periodic_noise(size, 5501)
    pits = np.clip((broad * 0.45 + fine * 0.4 + micro * 0.15 - 0.58) * 3.5, 0, 1)

    # Blue industrial enamel over steel: scratches expose a metallic substrate.
    scratch = np.clip((fine * 0.65 + micro * 0.35 - 0.70) * 5.0, 0, 1)
    blue = np.stack((0.025 + 0.035 * broad, 0.12 + 0.16 * broad,
                     0.42 + 0.34 * broad), axis=-1)
    steel = np.stack((0.34 + 0.20 * fine, 0.39 + 0.22 * fine,
                      0.43 + 0.24 * fine), axis=-1)
    write_material(out_root, "blue_enamel", blue * (1 - scratch[..., None]) + steel * scratch[..., None],
                   fine * 0.55 + micro * 0.45, np.clip(0.24 + 0.5 * fine + scratch * 0.2, 0.12, 0.95),
                   np.clip(0.15 + scratch * 0.83, 0, 1), np.clip(0.62 + 0.38 * (1 - pits), 0, 1),
                   np.zeros((size, size, 3), np.float32), 3.4)

    # Oak: anisotropic grain formed from periodic wood-ring bands and fine pores.
    x = np.arange(size, dtype=np.float32)[None, :] / size
    grain = 0.5 + 0.5 * np.sin((x * 37.0 + broad * 0.12 + fine * 0.035) * 2 * np.pi)
    wood = np.clip(0.42 + 0.38 * grain + 0.13 * (broad - 0.5), 0, 1)
    oak = np.stack((0.20 + 0.42 * wood, 0.075 + 0.22 * wood, 0.025 + 0.12 * wood), axis=-1)
    oak_height = np.clip(grain * 0.68 + fine * 0.32, 0, 1)
    write_material(out_root, "oak_wood", oak, oak_height,
                   np.clip(0.48 + 0.38 * fine, 0.35, 0.96), np.zeros_like(broad),
                   np.clip(0.72 + 0.28 * (1 - pits), 0, 1),
                   np.zeros((size, size, 3), np.float32), 2.2)

    # Glazed ceramic: dielectric, smooth, subtle orange-peel micro normal.
    ceramic = np.stack((0.68 + 0.20 * broad, 0.73 + 0.18 * broad,
                        0.78 + 0.17 * broad), axis=-1)
    write_material(out_root, "glazed_ceramic", ceramic, fine * 0.25 + micro * 0.75,
                   np.clip(0.13 + 0.16 * fine, 0.08, 0.38), np.zeros_like(broad),
                   np.clip(0.94 + 0.06 * (1 - pits), 0, 1),
                   np.zeros((size, size, 3), np.float32), 0.65)

    # Concrete: porous, non-metallic and high roughness with restrained albedo range.
    concrete_value = np.clip(0.40 + 0.18 * broad + 0.10 * fine + 0.05 * micro, 0, 1)
    concrete = np.stack((concrete_value * 0.97, concrete_value, concrete_value * 1.04), axis=-1)
    write_material(out_root, "fine_concrete", concrete, broad * 0.55 + fine * 0.45,
                   np.clip(0.78 + 0.20 * fine, 0.65, 1), np.zeros_like(broad),
                   np.clip(0.48 + 0.52 * (1 - pits), 0, 1),
                   np.zeros((size, size, 3), np.float32), 4.2)

    print(f"Generated 4 tileable PBR materials ({size}x{size}, five maps each) in {out_root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
