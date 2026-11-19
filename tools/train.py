#!/usr/bin/env python3
"""Trening klasyfikatora gestów i eksport do TFLite int8 dla ST Edge AI.

    python train.py --data data --val-sessions ania_salon_2 --out model

Dane walidacyjne pochodzą z osobnych sesji. Losowy podział zawyżałby wynik,
bo sąsiednie klatki z jednego nagrania są prawie identyczne.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import cv2
import numpy as np
import tensorflow as tf

from gbframe import GESTURES, IMAGE_SIZE

SEED = 42


def load_sessions(data_dir: Path, sessions: list[str]) -> tuple[np.ndarray, np.ndarray]:
    images, labels = [], []
    for session in sessions:
        for label, name in enumerate(GESTURES):
            for path in sorted((data_dir / session / name).glob("*.png")):
                image = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
                if image is None or image.shape != (IMAGE_SIZE, IMAGE_SIZE):
                    raise ValueError(f"Nieprawidłowe zdjęcie: {path}")
                images.append(image)
                labels.append(label)
    if not images:
        raise ValueError(f"Brak zdjęć w sesjach: {sessions}")
    return np.stack(images)[..., None].astype(np.float32) / 255.0, np.array(labels, dtype=np.int32)


def _batch_norm() -> tf.keras.layers.Layer:
    # Przy domyślnym momentum 0.99 i małym zbiorze statystyki doganiają wagi dopiero
    # po wielu epokach. Do tego czasu val_loss nie spada i EarlyStopping przywraca
    # bezużyteczne wagi (model odpowiadał wtedy zawsze "none").
    return tf.keras.layers.BatchNormalization(momentum=0.9)


def build_model() -> tf.keras.Model:
    """Mała sieć z konwolucjami separowalnymi, wejście w zakresie 0..1."""
    inputs = tf.keras.Input((IMAGE_SIZE, IMAGE_SIZE, 1))
    x = tf.keras.layers.Conv2D(16, 3, strides=2, padding="same", use_bias=False)(inputs)
    x = _batch_norm()(x)
    x = tf.keras.layers.ReLU(6.0)(x)
    for filters, strides in ((32, 2), (64, 2), (64, 1), (96, 2)):
        x = tf.keras.layers.DepthwiseConv2D(3, strides=strides, padding="same", use_bias=False)(x)
        x = _batch_norm()(x)
        x = tf.keras.layers.ReLU(6.0)(x)
        x = tf.keras.layers.Conv2D(filters, 1, use_bias=False)(x)
        x = _batch_norm()(x)
        x = tf.keras.layers.ReLU(6.0)(x)
    x = tf.keras.layers.GlobalAveragePooling2D()(x)
    x = tf.keras.layers.Dropout(0.2)(x)
    outputs = tf.keras.layers.Dense(len(GESTURES), activation="softmax")(x)
    return tf.keras.Model(inputs, outputs)


def build_augmentation() -> tf.keras.Sequential:
    """Bez odbicia w poziomie, bo zamieniłoby ono gest w lewo na gest w prawo."""
    return tf.keras.Sequential(
        [
            tf.keras.layers.RandomRotation(0.03, fill_mode="reflect", seed=SEED),
            tf.keras.layers.RandomTranslation(0.1, 0.1, fill_mode="reflect", seed=SEED),
            tf.keras.layers.RandomZoom(0.15, fill_mode="reflect", seed=SEED),
            tf.keras.layers.RandomBrightness(0.25, value_range=(0.0, 1.0), seed=SEED),
            tf.keras.layers.RandomContrast(0.25, value_range=(0.0, 1.0), seed=SEED),
        ]
    )


def make_dataset(x: np.ndarray, y: np.ndarray, batch: int, augment: tf.keras.Sequential | None) -> tf.data.Dataset:
    ds = tf.data.Dataset.from_tensor_slices((x, y))
    if augment is not None:
        ds = ds.shuffle(len(x), seed=SEED, reshuffle_each_iteration=True)
    ds = ds.batch(batch)
    if augment is not None:
        ds = ds.map(lambda a, b: (tf.clip_by_value(augment(a, training=True), 0.0, 1.0), b),
                    num_parallel_calls=tf.data.AUTOTUNE)
    return ds.prefetch(tf.data.AUTOTUNE)


def export_int8(model: tf.keras.Model, calibration: np.ndarray, path: Path) -> None:
    def representative():
        # Czarny i biały obraz ustalają zakres wejścia na pełne 0..1. Dzięki temu
        # każdy trening daje skalę 1/255 i na N6 wystarczy int8 = piksel - 128.
        yield [np.zeros((1, IMAGE_SIZE, IMAGE_SIZE, 1), dtype=np.float32)]
        yield [np.ones((1, IMAGE_SIZE, IMAGE_SIZE, 1), dtype=np.float32)]
        rng = np.random.default_rng(SEED)
        for index in rng.permutation(len(calibration))[:300]:
            yield [calibration[index : index + 1]]

    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    converter.representative_dataset = representative
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    path.write_bytes(converter.convert())


def evaluate_int8(path: Path, x: np.ndarray, y: np.ndarray) -> tuple[float, np.ndarray, dict]:
    """Ocena modelu po kwantyzacji, czyli tego, który naprawdę trafi na N6."""
    interpreter = tf.lite.Interpreter(model_path=str(path))
    interpreter.allocate_tensors()
    in_detail = interpreter.get_input_details()[0]
    out_detail = interpreter.get_output_details()[0]
    in_scale, in_zero = in_detail["quantization"]

    confusion = np.zeros((len(GESTURES), len(GESTURES)), dtype=np.int64)
    for image, label in zip(x, y):
        quantized = np.clip(np.round(image / in_scale + in_zero), -128, 127).astype(np.int8)
        interpreter.set_tensor(in_detail["index"], quantized[None, ...])
        interpreter.invoke()
        confusion[label, int(np.argmax(interpreter.get_tensor(out_detail["index"])[0]))] += 1

    quant = {
        "input_scale": float(in_scale),
        "input_zero_point": int(in_zero),
        "output_scale": float(out_detail["quantization"][0]),
        "output_zero_point": int(out_detail["quantization"][1]),
    }
    return float(np.trace(confusion) / max(1, confusion.sum())), confusion, quant


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", type=Path, default=Path(__file__).parent / "data")
    ap.add_argument("--val-sessions", nargs="+", required=True, help="sesje tylko do walidacji")
    ap.add_argument("--out", type=Path, default=Path(__file__).parent / "model")
    ap.add_argument("--epochs", type=int, default=60)
    ap.add_argument("--batch", type=int, default=32)
    args = ap.parse_args()

    all_sessions = sorted(p.name for p in args.data.iterdir() if p.is_dir())
    missing = sorted(set(args.val_sessions) - set(all_sessions))
    if missing:
        ap.error(f"nie ma takich sesji: {missing}. Dostępne: {all_sessions}")
    train_sessions = [s for s in all_sessions if s not in args.val_sessions]
    if not train_sessions:
        ap.error("potrzebna jest co najmniej jedna sesja treningowa poza walidacyjnymi")

    tf.keras.utils.set_random_seed(SEED)
    x_train, y_train = load_sessions(args.data, train_sessions)
    x_val, y_val = load_sessions(args.data, args.val_sessions)
    print(f"Trening: {len(x_train)} zdjęć z {train_sessions}")
    print(f"Walidacja: {len(x_val)} zdjęć z {args.val_sessions}")

    counts = np.bincount(y_train, minlength=len(GESTURES))
    if (counts == 0).any():
        empty = [GESTURES[i] for i in np.flatnonzero(counts == 0)]
        ap.error(f"brak zdjęć treningowych dla klas: {empty}")
    class_weight = {i: len(y_train) / (len(GESTURES) * int(c)) for i, c in enumerate(counts)}

    model = build_model()
    model.summary()
    model.compile(optimizer=tf.keras.optimizers.Adam(1e-3),
                  loss="sparse_categorical_crossentropy", metrics=["accuracy"])
    model.fit(
        make_dataset(x_train, y_train, args.batch, build_augmentation()),
        validation_data=make_dataset(x_val, y_val, args.batch, None),
        epochs=args.epochs,
        class_weight=class_weight,
        callbacks=[
            tf.keras.callbacks.EarlyStopping(monitor="val_loss", patience=12, restore_best_weights=True),
            tf.keras.callbacks.ReduceLROnPlateau(monitor="val_loss", factor=0.5, patience=4),
        ],
        verbose=2,
    )

    args.out.mkdir(parents=True, exist_ok=True)
    tflite_path = args.out / "gesture_int8.tflite"
    export_int8(model, x_train, tflite_path)
    accuracy, confusion, quant = evaluate_int8(tflite_path, x_val, y_val)

    print(f"\nModel: {tflite_path} ({tflite_path.stat().st_size / 1024:.1f} KiB)")
    print(f"Trafność int8 na sesjach walidacyjnych: {accuracy:.3f}")
    print("Macierz pomyłek (wiersz = prawda, kolumna = wynik):")
    print(" " * 7 + " ".join(f"{name:>6}" for name in GESTURES))
    for name, row in zip(GESTURES, confusion):
        print(f"{name:>6} " + " ".join(f"{value:6d}" for value in row))

    meta = {
        "gestures": list(GESTURES),
        "val_accuracy_int8": accuracy,
        "train_sessions": train_sessions,
        "val_sessions": args.val_sessions,
        "confusion": confusion.tolist(),
        **quant,
    }
    (args.out / "model_meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
