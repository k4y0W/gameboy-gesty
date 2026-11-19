"""Testy bez sprzętu: python tools/tests/test_tools.py"""

from __future__ import annotations

import os
import pty
import re
import sys
import threading
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from gbframe import GESTURES, FrameParser, crc16, encode_frame, open_camera_port, read_frames  # noqa: E402


class CrcTest(unittest.TestCase):
    def test_known_vector(self):
        self.assertEqual(crc16(b"123456789"), 0x29B1)


class ParserTest(unittest.TestCase):
    def setUp(self):
        self.pixels = bytes(i % 251 for i in range(96 * 96))
        self.wire = encode_frame(5, 96, 96, self.pixels)

    def test_clean_frame_in_small_chunks(self):
        parser = FrameParser()
        frames = []
        for i in range(0, len(self.wire), 17):
            frames.extend(parser.feed(self.wire[i : i + 17]))
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 5)
        self.assertEqual(frames[0].pixels, self.pixels)

    def test_skips_garbage_and_false_magic(self):
        parser = FrameParser()
        junk = b"ets Jul 29 2019\r\n\xa5\xa5\x5a\x01\xff\xa5"
        frames = list(parser.feed(junk + self.wire))
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].pixels, self.pixels)

    def test_corrupted_frame_dropped_next_kept(self):
        broken = bytearray(self.wire)
        broken[200] ^= 0x10
        parser = FrameParser()
        frames = list(parser.feed(bytes(broken) + encode_frame(6, 96, 96, self.pixels)))
        self.assertEqual([f.seq for f in frames], [6])
        self.assertGreaterEqual(parser.errors, 1)

    def test_truncated_frame_does_not_block_next(self):
        parser = FrameParser()
        stream = self.wire[:5000] + encode_frame(9, 96, 96, self.pixels) + encode_frame(10, 96, 96, self.pixels)
        frames = list(parser.feed(stream))
        self.assertIn(10, [f.seq for f in frames])


class SerialTest(unittest.TestCase):
    def test_reads_frames_through_real_port(self):
        """Prawdziwy pyserial na wirtualnym porcie, bez fizycznego urządzenia."""
        master, slave = pty.openpty()
        import tty

        tty.setraw(slave)
        wire = b"boot log\r\n" + b"".join(
            encode_frame(i, 96, 96, bytes([i]) * (96 * 96)) for i in range(3)
        )
        writer = threading.Thread(target=lambda: os.write(master, wire), daemon=True)
        # macOS nie pozwala ustawić niestandardowej prędkości na wirtualnym porcie.
        with open_camera_port(os.ttyname(slave), 115200) as ser:
            writer.start()
            frames = read_frames(ser)
            seqs = [next(frames).seq for _ in range(3)]
        writer.join(timeout=5)
        os.close(master)
        os.close(slave)
        self.assertEqual(seqs, [0, 1, 2])


class ClassOrderTest(unittest.TestCase):
    def test_python_matches_c_enum(self):
        header = (ROOT / "core" / "include" / "gesture.h").read_text(encoding="utf-8")
        found = {m[0].lower(): int(m[1]) for m in re.findall(r"GESTURE_(\w+) = (\d+)", header)}
        count = found.pop("count")
        self.assertEqual(count, len(GESTURES))
        self.assertEqual(tuple(sorted(found, key=found.get)), GESTURES)


if __name__ == "__main__":
    unittest.main()
