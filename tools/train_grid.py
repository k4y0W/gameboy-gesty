#!/usr/bin/env python3
"""Trening detektora położenia dłoni (w stylu FOMO) i eksport do TFLite int8.

    python train_grid.py --data data_grid --out model_grid

Sieć dostaje obraz 96x96 i dla każdego pola siatki 12x12 zwraca trzy wartości:
tło, dłoń, pięść. Pole z najwyższą szansą na dłoń wyznacza jej położenie,
a z położenia gra wybiera kierunek. Dane przygotowuje prepare_grid.py.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np
import tensorflow as tf

from gbframe import IMAGE_SIZE

SEED = 42
GRID = 12
CLASSES = ("tlo", "dlon", "piesc")
IGNORE = 255


def _batch_norm() -> tf.keras.layers.Layer:
    return tf.keras.layers.BatchNormalization(momentum=0.9)  # powód: patrz train.py


def _separable(x: tf.Tensor, filters: int, strides: int) -> tf.Tensor:
    x = tf.keras.layers.DepthwiseConv2D(3, strides=strides, padding="same", use_bias=False)(x)
    x = _batch_norm()(x)
    x = tf.keras.layers.ReLU(6.0)(x)
    x = tf.keras.layers.Conv2D(filters, 1, use_bias=False)(x)
    x = _batch_norm()(x)
    return tf.keras.layers.ReLU(6.0)(x)


def build_model() -> tf.keras.Model:
    """Wejście 0..1, wyjście 12x12x3 bez softmaksu (liczy go dopiero funkcja straty i N6).

    Trzy warstwy na siatce 12x12 poszerzają pole widzenia każdego pola do ok. 60 pikseli,
    czyli do wielkości dłoni z bliska.
    """
    inputs = tf.keras.Input((IMAGE_SIZE, IMAGE_SIZE, 1))
    x = tf.keras.layers.Conv2D(16, 3, strides=2, padding="same", use_bias=False)(inputs)
    x = _batch_norm()(x)
    x = tf.keras.layers.ReLU(6.0)(x)
    for filters, strides in ((32, 2), (32, 1), (64, 2), (64, 1), (64, 1), (64, 1)):
        x = _separable(x, filters, strides)
    outputs = tf.keras.layers.Conv2D(len(CLASSES), 1)(x)
    return tf.keras.Model(inputs, outputs)


def make_loss(weights: list[float]):
    """Entropia krzyżowa na polach siatki z wagami klas; pola 255 nie liczą się wcale."""
    class_weights = tf.constant(weights, tf.float32)

    def loss(y_true: tf.Tensor, logits: tf.Tensor) -> tf.Tensor:
        labels = tf.cast(tf.reshape(y_true, tf.shape(logits)[:3]), tf.int32)
        valid = tf.not_equal(labels, IGNORE)
        safe = tf.where(valid, labels, 0)
        ce = tf.nn.sparse_softmax_cross_entropy_with_logits(labels=safe, logits=logits)
        w = tf.gather(class_weights, safe) * tf.cast(valid, tf.float32)
        return tf.reduce_sum(ce * w) / tf.maximum(tf.reduce_sum(w), 1.0)

    return loss


def make_dataset(images: np.ndarray, targets: np.ndarray, batch: int, augment: bool) -> tf.data.Dataset:
    ds = tf.data.Dataset.from_tensor_slices((images, targets))
    if augment:
        ds = ds.shuffle(min(len(images), 20000), seed=SEED, reshuffle_each_iteration=True)

    def prepare(image, target):
        image = tf.cast(image[..., None], tf.float32) / 255.0
        target = target[..., None]
        if augment:
            # Odbicie w poziomie jest tu bezpieczne: zmienia się tylko miejsce dłoni, i to w obu naraz.
            if tf.random.uniform(()) < 0.5:
                image = tf.image.flip_left_right(image)
                target = tf.image.flip_left_right(target)
            image = tf.image.random_brightness(image, 0.25)
            image = tf.image.random_contrast(image, 0.6, 1.4)
            image = tf.clip_by_value(image, 0.0, 1.0)
            image = image ** tf.random.uniform((), 0.7, 1.4)
        return image, target[..., 0]

    return ds.map(prepare, num_parallel_calls=tf.data.AUTOTUNE).batch(batch).prefetch(tf.data.AUTOTUNE)


def softmax(logits: np.ndarray) -> np.ndarray:
    e = np.exp(logits - logits.max(axis=-1, keepdims=True))
    return e / e.sum(axis=-1, keepdims=True)


def detection_report(probs: np.ndarray, targets: np.ndarray, threshold: float = 0.5) -> dict:
    """Ocena tak, jak liczy N6: najlepsze pole siatki, próg pewności i sąsiedztwo celu.

    Trafienie: wykryto dłoń najwyżej jedno pole od prawdziwego środka.
    Fałszywy alarm: wykryto dłoń na wycinku, na którym jej nie ma.
    """
    found = located = right_class = with_hand = 0
    false_alarm = without_hand = 0
    for p, t in zip(probs, targets):
        objectness = 1.0 - p[..., 0]
        objectness = np.where(t == IGNORE, 0.0, objectness)  # nie karzemy za luźne dłonie
        best = np.unravel_index(int(np.argmax(objectness)), objectness.shape)
        detected = objectness[best] >= threshold
        centers = np.argwhere((t == 1) | (t == 2))
        if len(centers) == 0:
            without_hand += 1
            false_alarm += int(detected)
            continue
        with_hand += 1
        if not detected:
            continue
        found += 1
        distance = np.max(np.abs(centers - np.array(best)), axis=1)
        nearest = int(np.argmin(distance))
        if distance[nearest] <= 1:
            located += 1
            true_class = t[tuple(centers[nearest])]
            right_class += int((2 if p[best][2] > p[best][1] else 1) == true_class)
    return {
        "wykryte": found / max(1, with_hand),
        "trafione_polozenie": located / max(1, with_hand),
        "dobra_klasa_przy_trafieniu": right_class / max(1, located),
        "falszywe_alarmy": false_alarm / max(1, without_hand),
        "z_dlonia": with_hand,
        "bez_dloni": without_hand,
    }


def export_int8(model: tf.keras.Model, calibration: np.ndarray, path: Path) -> None:
    def representative():
        # Czarny i biały obraz ustawiają skalę wejścia na 1/255, tak jak w train.py.
        yield [np.zeros((1, IMAGE_SIZE, IMAGE_SIZE, 1), dtype=np.float32)]
        yield [np.ones((1, IMAGE_SIZE, IMAGE_SIZE, 1), dtype=np.float32)]
        rng = np.random.default_rng(SEED)
        for index in rng.permutation(len(calibration))[:400]:
            yield [calibration[index : index + 1, ..., None].astype(np.float32) / 255.0]

    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    converter.representative_dataset = representative
    converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    path.write_bytes(converter.convert())


def predict_int8(path: Path, images: np.ndarray) -> np.ndarray:
    interpreter = tf.lite.Interpreter(model_path=str(path))
    interpreter.allocate_tensors()
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]
    out_scale, out_zero = out["quantization"]
    result = np.zeros((len(images), GRID, GRID, len(CLASSES)), dtype=np.float32)
    for i, image in enumerate(images):
        interpreter.set_tensor(inp["index"], (image.astype(np.int16) - 128).astype(np.int8)[None, ..., None])
        interpreter.invoke()
        result[i] = (interpreter.get_tensor(out["index"])[0].astype(np.float32) - out_zero) * out_scale
    return softmax(result)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", type=Path, default=Path(__file__).parent / "data_grid")
    ap.add_argument("--out", type=Path, default=Path(__file__).parent / "model_grid")
    ap.add_argument("--epochs", type=int, default=70)
    ap.add_argument("--batch", type=int, default=64)
    ap.add_argument("--object-weight", type=float, default=5.0, help="waga pola ze środkiem dłoni względem tła")
    args = ap.parse_args()

    tf.keras.utils.set_random_seed(SEED)
    train = np.load(args.data / "train.npz")
    val = np.load(args.data / "val.npz")
    x_train, y_train = train["images"], train["targets"]
    x_val, y_val = val["images"], val["targets"]
    counts = [int(np.sum(y_train == c)) for c in range(len(CLASSES))]
    print(f"Trening: {len(x_train)}, walidacja: {len(x_val)}, pola tło/dłoń/pięść: {counts}")
    # Pięść wyrównujemy do dłoni, żeby obie klasy ważyły w sumie tyle samo.
    weights = [1.0, args.object_weight, args.object_weight * min(4.0, counts[1] / max(1, counts[2]))]
    print(f"Wagi klas: {weights}")

    model = build_model()
    model.summary()
    # Krok uczenia maleje płynnie do zera; ReduceLROnPlateau nie zadziałał, bo strata spadała do końca.
    steps = args.epochs * int(np.ceil(len(x_train) / args.batch))
    schedule = tf.keras.optimizers.schedules.CosineDecay(2e-3, decay_steps=steps, alpha=0.02)
    model.compile(optimizer=tf.keras.optimizers.Adam(schedule), loss=make_loss(weights))
    model.fit(
        make_dataset(x_train, y_train, args.batch, augment=True),
        validation_data=make_dataset(x_val, y_val, args.batch, augment=False),
        epochs=args.epochs,
        callbacks=[
            tf.keras.callbacks.EarlyStopping(monitor="val_loss", patience=10, restore_best_weights=True),
        ],
        verbose=2,
    )

    args.out.mkdir(parents=True, exist_ok=True)
    float_report = detection_report(softmax(model.predict(x_val[..., None].astype(np.float32) / 255.0, verbose=0)), y_val)
    tflite_path = args.out / "grid_int8.tflite"
    export_int8(model, x_train, tflite_path)
    int8_report = detection_report(predict_int8(tflite_path, x_val), y_val)

    print(f"\nModel: {tflite_path} ({tflite_path.stat().st_size / 1024:.1f} KiB)")
    for name, report in (("float", float_report), ("int8", int8_report)):
        print(f"{name:>5}: " + ", ".join(f"{k}={v:.3f}" if isinstance(v, float) else f"{k}={v}"
                                         for k, v in report.items()))
    meta = {"classes": list(CLASSES), "grid": GRID, "weights": weights, "float": float_report, "int8": int8_report}
    (args.out / "model_meta.json").write_text(json.dumps(meta, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
