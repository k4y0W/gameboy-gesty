#!/usr/bin/env python3
"""Zapisuje wagi modelu TFLite int8 jako plik nagłówkowy C dla core/src/gesture_net.c.

    python export_model_c.py --model model/gesture_int8.tflite

Obsługuje dokładnie układ sieci z train.py: konwolucje i konwolucje głębokościowe
z ReLU6, średnią po mapie cech i warstwę gęstą. Inny układ kończy się błędem.
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path

import numpy as np
import tensorflow as tf

ROOT = Path(__file__).resolve().parents[1]


def quantize_multiplier(real: float) -> tuple[int, int]:
    """Jak QuantizeMultiplier w TensorFlow Lite: real = mult / 2^31 * 2^shift."""
    if real == 0.0:
        return 0, 0
    q, shift = math.frexp(real)
    q_fixed = int(math.floor(q * (1 << 31) + 0.5))
    if q_fixed == (1 << 31):
        q_fixed //= 2
        shift += 1
    if shift < -31:
        return 0, 0
    return q_fixed, shift


def tf_round(x: float) -> int:
    return int(math.floor(x + 0.5)) if x >= 0 else -int(math.floor(-x + 0.5))


def c_array(kind: str, name: str, values) -> str:
    flat = [int(v) for v in np.asarray(values).reshape(-1)]
    lines = []
    for i in range(0, len(flat), 24):
        lines.append("    " + ", ".join(str(v) for v in flat[i : i + 24]) + ",")
    return f"static const {kind} {name}[{len(flat)}] = {{\n" + "\n".join(lines) + "\n};\n"


def same_padding(in_size: int, out_size: int, kernel: int, stride: int) -> int:
    total = max((out_size - 1) * stride + kernel - in_size, 0)
    return total // 2


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--model", type=Path, default=Path(__file__).parent / "model" / "gesture_int8.tflite")
    ap.add_argument("--out", type=Path, default=ROOT / "core" / "include" / "gesture_net_data.h")
    args = ap.parse_args()

    interpreter = tf.lite.Interpreter(
        model_path=str(args.model),
        experimental_op_resolver_type=tf.lite.experimental.OpResolverType.BUILTIN_REF,  # bez XNNPACK
    )
    interpreter.allocate_tensors()
    details = {d["index"]: d for d in interpreter.get_tensor_details()}

    def scale(t):
        return details[t]["quantization_parameters"]["scales"].astype(np.float64)

    def zero_point(t):
        return int(details[t]["quantization_parameters"]["zero_points"][0])

    def shape(t):
        return [int(v) for v in details[t]["shape"]]

    ops = interpreter._get_ops_details()
    names = [op["op_name"] for op in ops]
    expected_tail = ["MEAN", "FULLY_CONNECTED", "SOFTMAX"]
    if names[-3:] != expected_tail or any(n not in ("CONV_2D", "DEPTHWISE_CONV_2D") for n in names[:-3]):
        raise SystemExit(f"Nieobsługiwany układ sieci: {names}")

    parts = [
        "/* Wygenerowane przez tools/export_model_c.py. Nie edytuj ręcznie. */\n",
        "#ifndef GESTURE_NET_DATA_H\n#define GESTURE_NET_DATA_H\n\n#include <stdint.h>\n\n",
        "#define GN_KIND_CONV 0\n#define GN_KIND_DEPTHWISE 1\n\n",
        "typedef struct {\n    uint8_t kind, kernel, stride, pad_top, pad_left;\n"
        "    uint16_t in_h, in_w, in_c, out_h, out_w, out_c;\n"
        "    const int8_t *weights;\n    const int32_t *bias;\n    const int32_t *mult;\n    const int8_t *shift;\n"
        "    int32_t in_zp, out_zp, act_min, act_max;\n} gn_layer_t;\n\n",
    ]
    layer_entries = []
    max_activation = 0

    for i, op in enumerate(ops[:-3]):
        t_in, t_w, t_b = (int(v) for v in op["inputs"])
        t_out = int(op["outputs"][0])
        _, in_h, in_w, in_c = shape(t_in)
        _, out_h, out_w, out_c = shape(t_out)
        w = interpreter.get_tensor(t_w)
        b = interpreter.get_tensor(t_b)
        kernel = w.shape[1]
        stride = int(round(in_h / out_h))
        depthwise = op["op_name"] == "DEPTHWISE_CONV_2D"

        in_scale = float(scale(t_in)[0])
        out_scale = float(scale(t_out)[0])
        mults, shifts = zip(*(quantize_multiplier(in_scale * ws / out_scale) for ws in scale(t_w)))
        out_zp = zero_point(t_out)
        act_min = max(-128, out_zp + tf_round(0.0 / out_scale))
        act_max = min(127, out_zp + tf_round(6.0 / out_scale))
        max_activation = max(max_activation, out_h * out_w * out_c)

        parts.append(c_array("int8_t", f"gn_w{i}", w))
        parts.append(c_array("int32_t", f"gn_b{i}", b))
        parts.append(c_array("int32_t", f"gn_m{i}", mults))
        parts.append(c_array("int8_t", f"gn_s{i}", shifts))
        layer_entries.append(
            f"    {{{1 if depthwise else 0}, {kernel}, {stride}, {same_padding(in_h, out_h, kernel, stride)}, "
            f"{same_padding(in_w, out_w, kernel, stride)}, {in_h}, {in_w}, {in_c}, {out_h}, {out_w}, {out_c}, "
            f"gn_w{i}, gn_b{i}, gn_m{i}, gn_s{i}, {zero_point(t_in)}, {out_zp}, {act_min}, {act_max}}},"
        )

    mean_op, fc_op, _ = ops[-3:]
    t_mean_in, t_mean_out = int(mean_op["inputs"][0]), int(mean_op["outputs"][0])
    _, mh, mw, channels = shape(t_mean_in)
    pool_mult, pool_shift = quantize_multiplier(float(scale(t_mean_in)[0]) / (float(scale(t_mean_out)[0]) * mh * mw))

    t_fc_in, t_fc_w, t_fc_b = (int(v) for v in fc_op["inputs"])
    t_fc_out = int(fc_op["outputs"][0])
    fc_w = interpreter.get_tensor(t_fc_w)
    fc_b = interpreter.get_tensor(t_fc_b)
    fc_in_scale = float(scale(t_fc_in)[0])
    fc_out_scale = float(scale(t_fc_out)[0])
    w_scales = scale(t_fc_w)
    if len(w_scales) == 1:
        w_scales = np.repeat(w_scales, fc_w.shape[0])
    fc_mults, fc_shifts = zip(*(quantize_multiplier(fc_in_scale * ws / fc_out_scale) for ws in w_scales))

    parts.append(c_array("int8_t", "GN_FC_WEIGHTS", fc_w))
    parts.append(c_array("int32_t", "GN_FC_BIAS", fc_b))
    parts.append(c_array("int32_t", "GN_FC_MULT", fc_mults))
    parts.append(c_array("int8_t", "GN_FC_SHIFT", fc_shifts))
    parts.append(f"#define GN_LAYER_COUNT {len(layer_entries)}\n")
    parts.append(f"#define GN_MAX_ACTIVATION {max_activation}\n")
    parts.append(f"#define GN_MAX_CHANNELS {max(int(e.split(', ')[10]) for e in layer_entries)}\n")
    parts.append(f"#define GN_POOL_CHANNELS {channels}\n")
    parts.append(f"#define GN_POOL_IN_ZP {zero_point(t_mean_in)}\n")
    parts.append(f"#define GN_POOL_OUT_ZP {zero_point(t_mean_out)}\n")
    parts.append(f"#define GN_POOL_MULT {pool_mult}\n#define GN_POOL_SHIFT {pool_shift}\n")
    parts.append(f"#define GN_FC_IN_ZP {zero_point(t_fc_in)}\n#define GN_FC_OUT_ZP {zero_point(t_fc_out)}\n")
    parts.append(f"#define GN_LOGIT_ZP {zero_point(t_fc_out)}\n#define GN_LOGIT_SCALE {fc_out_scale!r}f\n\n")
    parts.append("static const gn_layer_t GN_LAYERS[GN_LAYER_COUNT] = {\n" + "\n".join(layer_entries) + "\n};\n\n")
    parts.append("#endif\n")

    args.out.write_text("".join(parts), encoding="utf-8")
    print(f"Zapisano {args.out} ({args.out.stat().st_size / 1024:.0f} KiB tekstu), warstw: {len(layer_entries)}, "
          f"największa aktywacja: {max_activation} B")


if __name__ == "__main__":
    main()
