#!/usr/bin/env python3
"""Zbieranie zdjęć gestów z ESP32-CAM.

    python collect.py --port /dev/cu.usbserial-XXXX --session ania_salon_1

Klawisze: 0-5 wybór klasy, spacja start/stop zapisu, q wyjście.
Zdjęcia trafiają do data/<sesja>/<klasa>/. Każda sesja (osoba, miejsce, światło)
powinna mieć osobną nazwę, bo train.py dzieli dane właśnie według sesji.
"""

from __future__ import annotations

import argparse
import time
from pathlib import Path

import cv2
import numpy as np

from gbframe import GESTURES, open_camera_port, read_frames

PREVIEW_SCALE = 5


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=460800)
    ap.add_argument("--session", required=True, help="nazwa sesji, np. ania_salon_1")
    ap.add_argument("--out", type=Path, default=Path(__file__).parent / "data")
    ap.add_argument("--every", type=int, default=2, help="zapisuj co N-tą klatkę, bo sąsiednie są prawie takie same")
    args = ap.parse_args()

    label = 0
    recording = False
    saved = {name: len(list((args.out / args.session / name).glob("*.png"))) for name in GESTURES}
    fps, last_time, count = 0.0, time.monotonic(), 0

    with open_camera_port(args.port, args.baud) as ser:
        for index, frame in enumerate(read_frames(ser)):
            image = np.frombuffer(frame.pixels, dtype=np.uint8).reshape(frame.height, frame.width)

            count += 1
            now = time.monotonic()
            if now - last_time >= 1.0:
                fps, last_time, count = count / (now - last_time), now, 0

            name = GESTURES[label]
            if recording and index % args.every == 0:
                folder = args.out / args.session / name
                folder.mkdir(parents=True, exist_ok=True)
                cv2.imwrite(str(folder / f"{time.time_ns()}.png"), image)
                saved[name] += 1

            view = cv2.cvtColor(
                cv2.resize(image, None, fx=PREVIEW_SCALE, fy=PREVIEW_SCALE, interpolation=cv2.INTER_NEAREST),
                cv2.COLOR_GRAY2BGR,
            )
            status = "ZAPIS" if recording else "stop"
            color = (0, 0, 255) if recording else (0, 255, 0)
            cv2.putText(view, f"{label}:{name} [{status}] {saved[name]} img", (6, 20),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 1, cv2.LINE_AA)
            cv2.putText(view, f"{fps:.1f} fps", (6, 40), cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 1, cv2.LINE_AA)
            cv2.imshow("gesty", view)

            key = cv2.waitKey(1) & 0xFF
            if key == ord("q"):
                break
            if key == ord(" "):
                recording = not recording
            elif ord("0") <= key < ord("0") + len(GESTURES):
                label = key - ord("0")
                recording = False  # zmiana klasy w trakcie zapisu dałaby błędne etykiety

    cv2.destroyAllWindows()
    print("Zapisane zdjęcia:", saved)


if __name__ == "__main__":
    main()
