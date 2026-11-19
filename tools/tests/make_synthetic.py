#!/usr/bin/env python3
"""Generuje sztuczne dane, żeby sprawdzić działanie train.py bez kamery.

Dobry wynik na tych danych mówi tylko, że skrypt działa. Nic nie mówi
o rozpoznawaniu prawdziwych dłoni.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from gbframe import GESTURES, IMAGE_SIZE  # noqa: E402

DIRECTIONS = {"up": (0, -1), "down": (0, 1), "left": (-1, 0), "right": (1, 0)}


def render(name: str, rng: np.random.Generator) -> np.ndarray:
    base = rng.integers(40, 130)
    image = np.clip(rng.normal(base, 15, (IMAGE_SIZE, IMAGE_SIZE)), 0, 255).astype(np.uint8)
    if name == "none":
        return image
    cx, cy = rng.integers(36, 60, 2)
    tone = int(rng.integers(180, 240))
    if name == "fist":
        cv2.circle(image, (int(cx), int(cy)), int(rng.integers(14, 22)), tone, -1)
        return image
    dx, dy = DIRECTIONS[name]
    length = int(rng.integers(20, 30))
    tip = (int(cx + dx * length), int(cy + dy * length))
    tail = (int(cx - dx * length), int(cy - dy * length))
    cv2.arrowedLine(image, tail, tip, tone, int(rng.integers(4, 8)), tipLength=0.5)
    return image


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--per-class", type=int, default=150)
    args = ap.parse_args()

    for seed, session in enumerate(("syn_a", "syn_b", "syn_val")):
        rng = np.random.default_rng(seed)
        for name in GESTURES:
            folder = args.out / session / name
            folder.mkdir(parents=True, exist_ok=True)
            for i in range(args.per_class):
                cv2.imwrite(str(folder / f"{i:05d}.png"), render(name, rng))


if __name__ == "__main__":
    main()
