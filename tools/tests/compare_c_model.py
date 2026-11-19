#!/usr/bin/env python3
"""Porównuje silnik C (core/src/gesture_net.c) z referencyjnym interpreterem TensorFlow Lite.

    python tests/compare_c_model.py --data data_grid/val.npz --limit 500

Kompiluje silnik jako bibliotekę na Macu, uruchamia oba na tych samych zdjęciach
i sprawdza, czy mapy wyników są identyczne lub różnią się najwyżej o jeden krok
kwantyzacji, a najlepsze pole siatki wychodzi to samo.
"""

from __future__ import annotations

import argparse
import ctypes
import subprocess
import tempfile
from pathlib import Path

import numpy as np
import tensorflow as tf

ROOT = Path(__file__).resolve().parents[2]


class GnOutput(ctypes.Structure):
    _fields_ = [
        ("values", ctypes.POINTER(ctypes.c_int8)),
        ("height", ctypes.c_int),
        ("width", ctypes.c_int),
        ("channels", ctypes.c_int),
        ("zero_point", ctypes.c_int32),
        ("scale", ctypes.c_float),
    ]


def build_library(out_dir: Path) -> ctypes.CDLL:
    lib = out_dir / "libgesture_net.dylib"
    subprocess.run(
        ["cc", "-O2", "-shared", "-fPIC", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "core" / "include"),
         str(ROOT / "core" / "src" / "gesture_net.c"), "-o", str(lib)],
        check=True,
    )
    library = ctypes.CDLL(str(lib))
    library.gesture_net_run.argtypes = [ctypes.c_void_p]
    library.gesture_net_run.restype = GnOutput
    return library


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--model", type=Path, default=ROOT / "tools" / "model_grid" / "grid_int8.tflite")
    ap.add_argument("--data", type=Path, default=ROOT / "tools" / "data_grid" / "val.npz")
    ap.add_argument("--limit", type=int, default=500, help="0 = wszystkie zdjęcia")
    args = ap.parse_args()

    images = np.load(args.data)["images"]
    if args.limit:
        images = images[:: max(1, len(images) // args.limit)][: args.limit]

    interpreter = tf.lite.Interpreter(
        model_path=str(args.model),
        experimental_op_resolver_type=tf.lite.experimental.OpResolverType.BUILTIN_REF,
    )
    interpreter.allocate_tensors()
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]

    with tempfile.TemporaryDirectory() as tmp:
        lib = build_library(Path(tmp))
        max_diff = 0
        best_mismatch = 0
        for image in images:
            pixels = np.ascontiguousarray(image, dtype=np.uint8)
            result = lib.gesture_net_run(pixels.ctypes.data)
            size = result.height * result.width * result.channels
            grid_c = np.ctypeslib.as_array(result.values, shape=(size,)).copy().reshape(
                result.height, result.width, result.channels)

            interpreter.set_tensor(inp["index"], (pixels.astype(np.int16) - 128).astype(np.int8)[None, ..., None])
            interpreter.invoke()
            grid_tf = interpreter.get_tensor(out["index"])[0]
            if grid_c.shape != grid_tf.shape or result.zero_point != out["quantization"][1]:
                raise SystemExit(f"Inny kształt lub punkt zerowy: C {grid_c.shape}, TF {grid_tf.shape}")

            max_diff = max(max_diff, int(np.max(np.abs(grid_c.astype(int) - grid_tf.astype(int)))))
            # Najlepsze pole według różnicy (dłoń lub pięść) - tło.
            score_c = np.maximum(grid_c[..., 1], grid_c[..., 2]).astype(int) - grid_c[..., 0]
            score_tf = np.maximum(grid_tf[..., 1], grid_tf[..., 2]).astype(int) - grid_tf[..., 0]
            best_mismatch += int(np.argmax(score_c) != np.argmax(score_tf) and score_tf.max() > 0)

    n = len(images)
    print(f"Zdjęcia: {n}, siatka {grid_tf.shape}")
    print(f"Największa różnica wyjścia: {max_diff} krok(ów) kwantyzacji")
    print(f"Inne najlepsze pole (gdy jest dłoń): {best_mismatch} ({best_mismatch / n:.2%})")
    if max_diff > 1 or best_mismatch > n * 0.01:
        raise SystemExit("Silnik C odbiega od TensorFlow bardziej niż zaokrąglenia")
    print("OK")


if __name__ == "__main__":
    main()
