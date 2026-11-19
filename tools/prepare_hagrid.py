#!/usr/bin/env python3
"""Przerabia próbkę HaGRID na zdjęcia 96x96 w skali szarości dla train.py.

    python -I prepare_hagrid.py --src external/hagrid30k/unpacked --out data_hagrid

Mapowanie klas HaGRID na nasze gesty:
  one (palec w górę)  -> up, a po obrocie o 90/180/270 stopni -> right/down/left
  dislike (kciuk w dół) -> down; tu ręka wchodzi do kadru od dołu, jak w prawdziwej grze
  fist                -> fist
  no_gesture, palm, stop, ok, peace, call, four, three, mute + fragmenty tła -> none
Pozostałe klasy (np. like, rock, two_up) są pomijane, bo przypominają
wskazywanie kierunku i myliłyby model.

Kierunki są w układzie obrazu: "left" to palec skierowany w lewą stronę zdjęcia.
Jeśli kamera widzi gracza z naprzeciwka, gra może potrzebować zamiany lewo/prawo.

Zdjęcia są dzielone na sesje według user_id, więc ta sama osoba nie trafia
jednocześnie do treningu i walidacji.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))

from gbframe import IMAGE_SIZE  # noqa: E402

NONE_SOURCES = {"no_gesture", "palm", "stop", "ok", "peace", "call", "four", "three", "mute"}
ROTATIONS = {
    "up": None,
    "right": cv2.ROTATE_90_CLOCKWISE,
    "down": cv2.ROTATE_180,
    "left": cv2.ROTATE_90_COUNTERCLOCKWISE,
}
TRAIN_SESSIONS = 4


def session_for(user_id: str, val_fraction: float) -> str:
    """Stały przydział osoby do sesji na podstawie skrótu identyfikatora."""
    value = int(hashlib.sha1(user_id.encode("utf-8")).hexdigest()[:8], 16) / 0xFFFFFFFF
    if value < val_fraction:
        return "hagrid_val"
    return f"hagrid_train_{int(value * 1000) % TRAIN_SESSIONS}"


def square_crop(gray: np.ndarray, box: tuple[float, float, float, float], scale: float,
                rng: np.random.Generator) -> np.ndarray:
    """Kwadrat wokół dłoni, z lekkim losowym przesunięciem; brzegi uzupełnia odbiciem."""
    h, w = gray.shape
    x, y, bw, bh = box[0] * w, box[1] * h, box[2] * w, box[3] * h
    side = max(bw, bh) * scale
    cx = x + bw / 2 + rng.uniform(-0.08, 0.08) * side
    cy = y + bh / 2 + rng.uniform(-0.08, 0.08) * side
    x0, y0 = int(round(cx - side / 2)), int(round(cy - side / 2))
    s = max(8, int(round(side)))
    pad = s
    padded = cv2.copyMakeBorder(gray, pad, pad, pad, pad, cv2.BORDER_REFLECT)
    crop = padded[y0 + pad : y0 + pad + s, x0 + pad : x0 + pad + s]
    return cv2.resize(crop, (IMAGE_SIZE, IMAGE_SIZE), interpolation=cv2.INTER_AREA)


def background_crop(gray: np.ndarray, boxes: list, rng: np.random.Generator) -> np.ndarray | None:
    """Fragment zdjęcia bez dłoni, podobny do tego, co kamera widzi bez gestu."""
    h, w = gray.shape
    for _ in range(20):
        side = int(rng.uniform(0.25, 0.6) * min(h, w))
        x0, y0 = int(rng.integers(0, w - side + 1)), int(rng.integers(0, h - side + 1))
        overlaps = False
        for bx, by, bw, bh in boxes:
            if not (x0 + side < bx * w or bx * w + bw * w < x0 or y0 + side < by * h or by * h + bh * h < y0):
                overlaps = True
                break
        if not overlaps:
            crop = gray[y0 : y0 + side, x0 : x0 + side]
            return cv2.resize(crop, (IMAGE_SIZE, IMAGE_SIZE), interpolation=cv2.INTER_AREA)
    return None


def camera_like(image: np.ndarray, rng: np.random.Generator) -> np.ndarray:
    """Lekkie rozmycie i szum, bo tania kamera daje mniej ostry obraz niż telefon."""
    if rng.random() < 0.6:
        image = cv2.GaussianBlur(image, (0, 0), rng.uniform(0.4, 1.2))
    noisy = image.astype(np.float32) + rng.normal(0, rng.uniform(0, 6), image.shape)
    return np.clip(noisy, 0, 255).astype(np.uint8)


def load_annotations(src: Path) -> dict[str, dict]:
    annotations: dict[str, dict] = {}
    for path in sorted(src.rglob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8"))
        if isinstance(data, dict):
            for image_id, entry in data.items():
                if isinstance(entry, dict) and "bboxes" in entry and "labels" in entry:
                    annotations[image_id] = entry
    return annotations


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--val-fraction", type=float, default=0.15)
    ap.add_argument("--max-none-per-image", type=int, default=1)
    args = ap.parse_args()

    rng = np.random.default_rng(42)
    annotations = load_annotations(args.src)
    images = {p.stem: p for p in args.src.rglob("*") if p.suffix.lower() in (".jpg", ".jpeg", ".png")}
    print(f"Adnotacje: {len(annotations)}, zdjęcia: {len(images)}")

    counts: dict[str, int] = {}
    missing = 0

    def save(session: str, label: str, image: np.ndarray, name: str) -> None:
        folder = args.out / session / label
        folder.mkdir(parents=True, exist_ok=True)
        cv2.imwrite(str(folder / f"{name}.png"), image)
        counts[label] = counts.get(label, 0) + 1

    for index, (image_id, entry) in enumerate(sorted(annotations.items())):
        path = images.get(image_id)
        if path is None:
            missing += 1
            continue
        gray = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
        if gray is None:
            missing += 1
            continue
        session = session_for(str(entry.get("user_id", image_id)), args.val_fraction)
        boxes = entry["bboxes"]

        none_saved = 0
        for k, (box, label) in enumerate(zip(boxes, entry["labels"])):
            name = f"{image_id}_{k}"
            scale = rng.uniform(1.4, 2.0)
            if label == "one":
                base = square_crop(gray, box, scale, rng)
                if rng.random() < 0.5:
                    base = cv2.flip(base, 1)  # lewa i prawa dłoń, kierunek "w górę" się nie zmienia
                for direction, rotation in ROTATIONS.items():
                    rotated = base if rotation is None else cv2.rotate(base, rotation)
                    save(session, direction, camera_like(rotated, rng), name)
            elif label == "dislike":
                crop = square_crop(gray, box, scale, rng)
                if rng.random() < 0.5:
                    crop = cv2.flip(crop, 1)
                save(session, "down", camera_like(crop, rng), f"{name}_kciuk")
            elif label == "fist":
                crop = square_crop(gray, box, scale, rng)
                if rng.random() < 0.5:
                    crop = cv2.flip(crop, 1)
                save(session, "fist", camera_like(crop, rng), name)
            elif label in NONE_SOURCES and none_saved < args.max_none_per_image:
                save(session, "none", camera_like(square_crop(gray, box, scale, rng), rng), name)
                none_saved += 1

        background = background_crop(gray, boxes, rng)
        if background is not None and rng.random() < 0.35:
            save(session, "none", camera_like(background, rng), f"{image_id}_bg")

        if index % 2000 == 0:
            print(f"  {index}/{len(annotations)} {counts}")

    print(f"Gotowe: {counts}, brakujące zdjęcia: {missing}")
    for session in sorted(p.name for p in args.out.iterdir() if p.is_dir()):
        per_class = {c.name: len(list(c.glob('*.png'))) for c in sorted((args.out / session).iterdir())}
        print(f"  {session}: {per_class}")


if __name__ == "__main__":
    main()
