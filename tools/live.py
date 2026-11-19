#!/usr/bin/env python3
"""Test modelu na żywo na Macu, zanim trafi na N6.

    python live.py --port /dev/cu.usbserial-XXXX                    kamera w programatorze
    python live.py --port /dev/cu.usbmodemXXXX --baud 2000000       obraz przekazywany przez Nucleo

Co pół sekundy wypisuje też rozpoznany gest w terminalu.
"""

from __future__ import annotations

import argparse
import time
from pathlib import Path

import cv2
import numpy as np
import tensorflow as tf

from gbframe import GESTURES, open_camera_port, read_frames

PREVIEW_SCALE = 5


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=460800)
    ap.add_argument("--model", type=Path, default=Path(__file__).parent / "model" / "gesture_int8.tflite")
    args = ap.parse_args()

    interpreter = tf.lite.Interpreter(model_path=str(args.model))
    interpreter.allocate_tensors()
    in_detail = interpreter.get_input_details()[0]
    out_detail = interpreter.get_output_details()[0]
    in_scale, in_zero = in_detail["quantization"]
    out_scale, out_zero = out_detail["quantization"]

    last_print = 0.0
    with open_camera_port(args.port, args.baud) as ser:
        for frame in read_frames(ser):
            image = np.frombuffer(frame.pixels, dtype=np.uint8).reshape(frame.height, frame.width)
            normalized = image[None, ..., None].astype(np.float32) / 255.0
            quantized = np.clip(np.round(normalized / in_scale + in_zero), -128, 127).astype(np.int8)
            interpreter.set_tensor(in_detail["index"], quantized)
            interpreter.invoke()
            scores = (interpreter.get_tensor(out_detail["index"])[0].astype(np.float32) - out_zero) * out_scale
            best = int(np.argmax(scores))
            now = time.monotonic()
            if now - last_print >= 0.5:
                ranking = ", ".join(f"{GESTURES[i]} {scores[i]:.2f}" for i in np.argsort(scores)[::-1][:3])
                print(f"{GESTURES[best]:>6}  ({ranking})", flush=True)
                last_print = now

            view = cv2.cvtColor(
                cv2.resize(image, None, fx=PREVIEW_SCALE, fy=PREVIEW_SCALE, interpolation=cv2.INTER_NEAREST),
                cv2.COLOR_GRAY2BGR,
            )
            cv2.putText(view, f"{GESTURES[best]} {scores[best]:.2f}", (6, 24),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 255, 0), 2, cv2.LINE_AA)
            cv2.imshow("model", view)
            if cv2.waitKey(1) & 0xFF == ord("q"):
                break

    cv2.destroyAllWindows()


if __name__ == "__main__":
    main()
