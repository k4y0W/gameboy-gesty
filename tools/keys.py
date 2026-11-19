#!/usr/bin/env python3
"""Sterowanie Snake'iem z klawiatury Maca i podgląd logów z Nucleo.

    python keys.py                       sam znajdzie port ST-LINK
    python keys.py --port /dev/cu.usbmodemXXXX

Klawisze: W A S D strzałki, spacja lub J = A, K = B, Enter = START, M lustro, R obrót kamery, Q wyjście.
"""

from __future__ import annotations

import argparse
import glob
import select
import sys
import termios
import tty

import serial


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--baud", type=int, default=2000000)
    args = ap.parse_args()

    port = args.port or next(iter(sorted(glob.glob("/dev/cu.usbmodem*"))), None)
    if port is None:
        sys.exit("Nie znaleziono portu ST-LINK. Czy Nucleo jest podłączone?")

    ser = serial.Serial(port, args.baud, timeout=0)
    old = termios.tcgetattr(sys.stdin)
    print(f"Port {port}. W A S D, spacja=A, K=B, Enter=START, M lustro, R obrót, Q wyjście.\r")
    try:
        tty.setcbreak(sys.stdin.fileno())
        while True:
            ready, _, _ = select.select([sys.stdin, ser], [], [], 0.1)
            if sys.stdin in ready:
                key = sys.stdin.read(1)
                if key.lower() == "q":
                    break
                ser.write(key.encode("ascii", "ignore"))
            if ser in ready:
                data = ser.read(4096)
                # Pokazuje tylko tekst; ewentualne binarne klatki obrazu są pomijane.
                text = bytes(b for b in data if 32 <= b < 127 or b in (10, 13)).decode("ascii")
                sys.stdout.write(text)
                sys.stdout.flush()
    finally:
        termios.tcsetattr(sys.stdin, termios.TCSADRAIN, old)
        ser.close()


if __name__ == "__main__":
    main()
