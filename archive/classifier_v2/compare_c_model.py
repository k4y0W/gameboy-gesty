#!/usr/bin/env python3
"""Porównuje silnik C (core/src/gesture_net.c) z referencyjnym interpreterem TensorFlow Lite.

    python tests/compare_c_model.py --data data_hagrid/hagrid_val

Kompiluje silnik jako bibliotekę na Macu, uruchamia oba na tych samych zdjęciach
i sprawdza, czy wyniki są identyczne lub różnią się najwyżej o jeden krok kwantyzacji.
"""

from __future__ import annotations

import argparse
import ctypes
import subprocess
import sys
import tempfile
from pathlib import Path

import cv2
import numpy as np
import tensorflow as tf

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from gbframe import GESTURES  # noqa: E402


def build_library(out_dir: Path) -> ctypes.CDLL:
    lib = out_dir / "libgesture_net.dylib"
    subprocess.run(
        ["cc", "-O2", "-shared", "-fPIC", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "core" / "include"),
         str(ROOT / "core" / "src" / "gesture_net.c"), "-o", str(lib)],
        check=True,
    )
    return ctypes.CDLL(str(lib))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--model", type=Path, default=ROOT / "tools" / "model" / "gesture_int8.tflite")
    ap.add_argument("--data", type=Path, default=ROOT / "tools" / "data_hagrid" / "hagrid_val")
    ap.add_argument("--limit", type=int, default=0, help="0 = wszystkie zdjęcia")
    args = ap.parse_args()

    paths = sorted(args.data.rglob("*.png"))
    if args.limit:
        paths = paths[:: max(1, len(paths) // args.limit)][: args.limit]
    if not paths:
        raise SystemExit(f"Brak zdjęć w {args.data}")

    interpreter = tf.lite.Interpreter(
        model_path=str(args.model),
        experimental_op_resolver_type=tf.lite.experimental.OpResolverType.BUILTIN_REF,
        experimental_preserve_all_tensors=True,
    )
    interpreter.allocate_tensors()
    input_index = interpreter.get_input_details()[0]["index"]
    fc_output = int(interpreter._get_ops_details()[-2]["outputs"][0])

    with tempfile.TemporaryDirectory() as tmp:
        lib = build_library(Path(tmp))
        lib.gesture_net_run.argtypes = [ctypes.c_void_p, ctypes.c_void_p]

        max_diff = 0
        argmax_mismatch = 0
        correct_c = correct_tf = 0
        logits_c = np.zeros(len(GESTURES), dtype=np.int8)
        for path in paths:
            image = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
            pixels = np.ascontiguousarray(image, dtype=np.uint8)
            lib.gesture_net_run(pixels.ctypes.data, logits_c.ctypes.data)

            interpreter.set_tensor(input_index, (pixels.astype(np.int16) - 128).astype(np.int8)[None, ..., None])
            interpreter.invoke()
            logits_tf = interpreter.get_tensor(fc_output)[0]

            max_diff = max(max_diff, int(np.max(np.abs(logits_c.astype(int) - logits_tf.astype(int)))))
            argmax_mismatch += int(np.argmax(logits_c) != np.argmax(logits_tf))
            label = GESTURES.index(path.parent.name)
            correct_c += int(np.argmax(logits_c) == label)
            correct_tf += int(np.argmax(logits_tf) == label)

    n = len(paths)
    print(f"Zdjęcia: {n}")
    print(f"Największa różnica wyjścia: {max_diff} krok(ów) kwantyzacji")
    print(f"Różny wynik klasyfikacji: {argmax_mismatch} ({argmax_mismatch / n:.2%})")
    print(f"Trafność: C {correct_c / n:.3f}, TensorFlow {correct_tf / n:.3f}")
    if max_diff > 1 or argmax_mismatch > n * 0.005:
        raise SystemExit("Silnik C odbiega od TensorFlow bardziej niż zaokrąglenia")
    print("OK")


if __name__ == "__main__":
    main()
