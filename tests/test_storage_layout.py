"""The OTA application cannot move the credential store or alter the partition table."""
import csv
from pathlib import Path
import unittest


class StorageLayoutTests(unittest.TestCase):
    def test_ota_layout(self):
        rows = (Path(__file__).resolve().parents[1] / "partitions.csv").read_text().splitlines()
        layout = {}
        end = 0
        for row in csv.reader(lines for lines in rows if lines.strip() and not lines.startswith("#")):
            label, kind, subtype, addr, size = (field.strip() for field in row[:5])
            offset = int(addr, 0) if addr else end
            self.assertGreaterEqual(offset, end)
            end = offset + int(size, 0)
            self.assertNotIn(label, layout)
            layout[label] = (kind, subtype, offset, end)
        self.assertEqual(layout["ota_0"], ("app", "ota_0", 0x20000, 0x200000))
        self.assertEqual(layout["ota_1"], ("app", "ota_1", 0x200000, 0x3E0000))
        self.assertEqual(layout["guard_secure"], ("data", "nvs", 0x3E8000, 0x3F0000))
        self.assertEqual(layout["guard_meta"], ("data", "nvs", 0x3F0000, 0x3F4000))
        self.assertLessEqual(end, 4 * 1024 * 1024)
