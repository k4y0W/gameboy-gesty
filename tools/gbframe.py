"""Odbiór ramek z ESP32-CAM. Odpowiednik core/src/frame_protocol.c po stronie Maca."""

from __future__ import annotations

import struct
from dataclasses import dataclass
from typing import Iterator

# Kolejność wyjść modelu. Musi zgadzać się z gesture_t w core/include/gesture.h.
GESTURES = ("none", "up", "down", "left", "right", "fist")

IMAGE_SIZE = 96

_MAGIC = b"\xa5\x5a"
_VERSION = 1
_FORMAT_GRAY8 = 1
_HEADER_SIZE = 12
_CRC_SIZE = 2
_MAX_PIXELS = 320 * 240


def _build_crc_table() -> list[int]:
    table = []
    for i in range(256):
        crc = i << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
        table.append(crc)
    return table


_CRC_TABLE = _build_crc_table()


def crc16(data: bytes) -> int:
    """CRC-16/CCITT-FALSE."""
    crc = 0xFFFF
    for byte in data:
        crc = ((crc << 8) & 0xFFFF) ^ _CRC_TABLE[((crc >> 8) ^ byte) & 0xFF]
    return crc


@dataclass
class Frame:
    seq: int
    width: int
    height: int
    pixels: bytes


def encode_frame(seq: int, width: int, height: int, pixels: bytes) -> bytes:
    head = _MAGIC + struct.pack("<BBHHH", _VERSION, _FORMAT_GRAY8, seq & 0xFFFF, width, height)
    head += struct.pack("<H", crc16(head))
    return head + pixels + struct.pack("<H", crc16(pixels))


class FrameParser:
    """Wyszukuje ramki w strumieniu bajtów i pomija śmieci oraz uszkodzone dane."""

    def __init__(self) -> None:
        self._buffer = bytearray()
        self.frames_ok = 0
        self.errors = 0

    def feed(self, data: bytes) -> Iterator[Frame]:
        self._buffer.extend(data)
        buf = self._buffer
        while True:
            start = buf.find(_MAGIC)
            if start < 0:
                # Ostatni bajt może być początkiem znacznika z następnego odczytu.
                del buf[: max(0, len(buf) - 1)]
                return
            if start:
                del buf[:start]
            if len(buf) < _HEADER_SIZE:
                return

            version, fmt, seq, width, height, header_crc = struct.unpack_from("<BBHHHH", buf, 2)
            pixels = width * height
            if (
                header_crc != crc16(bytes(buf[:10]))
                or version != _VERSION
                or fmt != _FORMAT_GRAY8
                or not 0 < pixels <= _MAX_PIXELS
            ):
                self.errors += 1
                del buf[:1]
                continue

            total = _HEADER_SIZE + pixels + _CRC_SIZE
            if len(buf) < total:
                return

            payload = bytes(buf[_HEADER_SIZE : _HEADER_SIZE + pixels])
            expected = struct.unpack_from("<H", buf, _HEADER_SIZE + pixels)[0]
            if expected != crc16(payload):
                self.errors += 1
                del buf[:1]
                continue

            del buf[:total]
            self.frames_ok += 1
            yield Frame(seq, width, height, payload)


def open_camera_port(port: str, baud: int = 460800):
    """Otwiera port bez resetowania ESP32-CAM.

    Programator steruje przez DTR i RTS resetem oraz GPIO0, więc obie linie
    trzeba ustawić, zanim port zostanie otwarty.
    """
    import serial

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 0.1
    ser.dtr = False
    ser.rts = False
    ser.open()
    return ser


def read_frames(ser) -> Iterator[Frame]:
    parser = FrameParser()
    while True:
        data = ser.read(max(1, ser.in_waiting))
        if data:
            yield from parser.feed(data)
