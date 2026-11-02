"""Verify legacy icon opacity without including original game artwork."""
import importlib.util
from pathlib import Path
import struct
import tempfile
import unittest
import zlib

spec = importlib.util.spec_from_file_location('disc_icon', Path(__file__).resolve().parents[1] / 'tools/convert_disc_icon.py')
icon = importlib.util.module_from_spec(spec)
spec.loader.exec_module(icon)

class DiscIconTests(unittest.TestCase):
    def test_legacy_opacity_with_all_png_filters(self):
        rows = [bytes((20,40,60,0,80,100,120,15)), bytes((30,50,70,15,90,110,130,7))]
        for method in range(5):
            with self.subTest(filter=method), tempfile.TemporaryDirectory() as temporary:
                encoded = bytearray()
                previous = bytes(8)
                for row in rows:
                    encoded.append(method)
                    for x, value in enumerate(row):
                        left = row[x-4] if x >= 4 else 0
                        above = previous[x]
                        corner = previous[x-4] if x >= 4 else 0
                        p = left+above-corner
                        distances = (abs(p-left),abs(p-above),abs(p-corner))
                        predictor = (0,left,above,(left+above)//2,(left,above,corner)[distances.index(min(distances))])[method]
                        encoded.append((value-predictor)&255)
                    previous = row
                path = Path(temporary)/'icon.png'
                header = struct.pack('>IIBBBBB',2,2,8,6,0,0,0)
                path.write_bytes(b'\x89PNG\r\n\x1a\n'+icon.chunk(b'IHDR',header)+icon.chunk(b'IDAT',zlib.compress(encoded))+icon.chunk(b'IEND',b''))
                self.assertTrue(icon.normalize_alpha(path))
                raw = path.read_bytes()
                length = struct.unpack_from('>I', raw,33)[0]
                result = zlib.decompress(raw[41:41+length])
                self.assertEqual(result, bytes((0,20,40,60,0,80,100,120,255,0,30,50,70,255,90,110,130,119)))
                self.assertFalse(icon.normalize_alpha(path))

    def test_normal_opacity_is_unchanged(self):
        for alpha in (0,128,255):
            with self.subTest(alpha=alpha), tempfile.TemporaryDirectory() as temporary:
                path=Path(temporary)/'icon.png'
                original=b'\x89PNG\r\n\x1a\n'+icon.chunk(b'IHDR',struct.pack('>IIBBBBB',1,1,8,6,0,0,0))+icon.chunk(b'IDAT',zlib.compress(bytes((0,20,40,60,alpha))))+icon.chunk(b'IEND',b'')
                path.write_bytes(original)
                self.assertFalse(icon.normalize_alpha(path))
                self.assertEqual(path.read_bytes(),original)
