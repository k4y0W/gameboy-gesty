#!/usr/bin/env python3
"""Dane do detektora położenia dłoni: wycinki 96x96 z HaGRID i mapa 12x12 z celem.

    python -I prepare_grid.py --src external/hagrid30k/unpacked --out data_grid

Każde pole mapy 12x12 (8x8 pikseli obrazu) ma jedną z wartości:
  0 tło, 1 dłoń (dowolny gest oprócz pięści), 2 pięść,
  255 pomijane w treningu (okolica środka dłoni oraz luźno opuszczone dłonie
      z klasy no_gesture, które nie są ani tłem, ani wyraźnym gestem).
Jak w FOMO, sieć uczy się wskazywać pole ze środkiem dłoni, a nie rysować ramkę.

Dłoń trafia w losowe miejsce wycinka (również przy brzegach) i ma losową
wielkość, bo w grze o kierunku decyduje właśnie jej położenie w kadrze.
Podział na trening i walidację według user_id, jak w prepare_hagrid.py.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))

from gbframe import IMAGE_SIZE  # noqa: E402
from prepare_hagrid import camera_like, load_annotations, session_for  # noqa: E402

GRID = 12
BACKGROUND, HAND, FIST, IGNORE = 0, 1, 2, 255
IGNORE_LABELS = {"no_gesture"}
CORE_FRACTION = 0.6  # pola w środkowych 60% ramki dłoni są pomijane, poza samym środkiem


def grid_target(boxes: list[tuple[float, float, float, float, str]], x0: float, y0: float, side: float,
                flipped: bool) -> np.ndarray:
    """Mapa celu dla wycinka (x0, y0, side) w pikselach zdjęcia. Ramki też w pikselach."""
    target = np.zeros((GRID, GRID), dtype=np.uint8)
    centers = (np.arange(GRID) + 0.5) / GRID
    centers_to_mark = []
    for bx, by, bw, bh, label in boxes:
        cx = (bx + bw / 2 - x0) / side
        cy = (by + bh / 2 - y0) / side
        if flipped:
            cx = 1.0 - cx
        half_w = bw * CORE_FRACTION / 2 / side
        half_h = bh * CORE_FRACTION / 2 / side
        cols = np.abs(centers - cx) <= half_w
        rows = np.abs(centers - cy) <= half_h
        target[np.ix_(rows, cols)] = IGNORE
        if label not in IGNORE_LABELS and 0.0 <= cx < 1.0 and 0.0 <= cy < 1.0:
            centers_to_mark.append((int(cy * GRID), int(cx * GRID), FIST if label == "fist" else HAND))
    # Środki na końcu, żeby pomijany obszar innej dłoni ich nie zasłonił.
    for row, col, value in centers_to_mark:
        target[row, col] = value
    return target


def cut_square(gray: np.ndarray, x0: int, y0: int, side: int) -> np.ndarray:
    """Kwadrat, który może wystawać poza zdjęcie (mała dłoń przy krawędzi kadru).

    Brakującą część wypełnia powielony brzeg; odbicie lustrzane podwoiłoby dłonie.
    """
    h, w = gray.shape
    left, top = max(0, -x0), max(0, -y0)
    right, bottom = max(0, x0 + side - w), max(0, y0 + side - h)
    inner = gray[max(0, y0) : min(h, y0 + side), max(0, x0) : min(w, x0 + side)]
    if inner.size == 0:
        return np.full((side, side), int(gray.mean()), dtype=np.uint8)
    return cv2.copyMakeBorder(inner, top, bottom, left, right, cv2.BORDER_REPLICATE)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--val-fraction", type=float, default=0.15)
    ap.add_argument("--hand-crops", type=int, default=1, help="wycinki na dłoń z gestem innym niż pięść")
    ap.add_argument("--fist-crops", type=int, default=5, help="pięści jest ok. 17 razy mniej, stąd więcej wycinków")
    ap.add_argument("--background-crops", type=int, default=2,
                    help="losowe wycinki na zdjęcie, bez celowania w dłoń: uczą, że twarz i ubranie to tło")
    args = ap.parse_args()

    rng = np.random.default_rng(42)
    annotations = load_annotations(args.src)
    images = {p.stem: p for p in args.src.rglob("*") if p.suffix.lower() in (".jpg", ".jpeg", ".png")}
    print(f"Adnotacje: {len(annotations)}, zdjęcia: {len(images)}")

    out = {"train": ([], []), "val": ([], [])}
    stats = {"train": np.zeros(3, dtype=np.int64), "val": np.zeros(3, dtype=np.int64)}
    used = 0

    for index, (image_id, entry) in enumerate(sorted(annotations.items())):
        path = images.get(image_id)
        if path is None:
            continue
        gray = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
        if gray is None:
            continue
        used += 1
        split = "val" if session_for(str(entry.get("user_id", image_id)), args.val_fraction) == "hagrid_val" else "train"
        h, w = gray.shape
        boxes = [(b[0] * w, b[1] * h, b[2] * w, b[3] * h, label) for b, label in zip(entry["bboxes"], entry["labels"])]

        crops = []
        for bx, by, bw, bh, label in boxes:
            if label in IGNORE_LABELS:
                continue
            for _ in range(args.fist_crops if label == "fist" else args.hand_crops):
                size = max(bw, bh)
                side = size / rng.uniform(0.15, 0.5)
                u, v = rng.uniform(0.06, 0.94, size=2)
                crops.append((bx + bw / 2 - u * side, by + bh / 2 - v * side, side))
        for _ in range(args.background_crops):
            side = rng.uniform(0.2, 1.0) * min(h, w)
            crops.append((rng.uniform(0, w - side), rng.uniform(0, h - side), side))

        for x0, y0, side in crops:
            ix, iy, s = int(round(x0)), int(round(y0)), max(8, int(round(side)))
            crop = cv2.resize(cut_square(gray, ix, iy, s), (IMAGE_SIZE, IMAGE_SIZE), interpolation=cv2.INTER_AREA)
            flipped = bool(rng.random() < 0.5)
            if flipped:
                crop = cv2.flip(crop, 1)
            target = grid_target(boxes, ix, iy, s, flipped)
            out[split][0].append(camera_like(crop, rng))
            out[split][1].append(target)
            for value in (BACKGROUND, HAND, FIST):
                stats[split][value] += int(np.any(target == value)) if value else int(not np.any((target == HAND) | (target == FIST)))

        if index % 3000 == 0:
            print(f"  {index}/{len(annotations)} trening={len(out['train'][0])} walidacja={len(out['val'][0])}")

    args.out.mkdir(parents=True, exist_ok=True)
    for split, (xs, ys) in out.items():
        path = args.out / f"{split}.npz"
        np.savez_compressed(path, images=np.stack(xs), targets=np.stack(ys))
        bg, hand, fist = stats[split]
        print(f"{split}: {len(xs)} wycinków (bez dłoni {bg}, z dłonią {hand}, z pięścią {fist}) -> {path}")
    print(f"Użyte zdjęcia: {used}")


if __name__ == "__main__":
    main()
