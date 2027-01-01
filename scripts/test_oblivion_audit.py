"""Synthetic tests for the offline TES4 audit. No game data required."""

from collections import Counter
import io
import struct
import unittest
import zlib

from report_oblivion_conditions import branch_issues, calls, compare, records, registry


def instruction(opcode, body=b""):
    return struct.pack("<HH", opcode, len(body)) + body


class AuditTest(unittest.TestCase):
    def test_registry(self):
        functions, events, registered = registry()
        self.assertEqual(functions[123][0], "PayFine")
        self.assertNotIn(123, registered["command"])
        self.assertEqual(functions[365][0], "GetPlayerInSEWorld")
        self.assertIn(365, registered["condition"])
        self.assertIn(232, registered["command"])
        self.assertNotIn(232, registered["condition"])
        self.assertEqual(events[21][0], "OnLoad")
        self.assertIn(21, registered["event"])
        self.assertTrue({298, 299} <= registered["command"])

    def test_program(self):
        code = instruction(0x10, b"\x15\x00") + struct.pack("<HH", 28, 2)
        code += instruction(0x1129, b"X" + instruction(0x1fff))
        expression = b" rX\x00 X" + instruction(0x116d)
        code += instruction(0x16, struct.pack("<HH", 1, len(expression)) + expression)
        decoded = list(calls(code))
        self.assertEqual(decoded, [("event", 21), ("command", 297), ("expression", 365)])
        functions, events, _ = registry()
        counts = Counter()
        compare("begin OnLoad\nref1.saa .01 ; comment\nif GetPlayerInSEWorld\nendif\nend",
                decoded, functions, events, counts)
        self.assertEqual(counts, {"matched event": 1, "matched command": 1, "expression name present": 1})
        with self.assertRaises(ValueError):
            list(calls(code[:-1]))

    def test_branch_structure(self):
        begin, end = instruction(16, b"\0" * 6), instruction(17)
        start, otherwise, elseif, close = (instruction(op) for op in range(22, 26))
        nested = start + start + otherwise + close + elseif + otherwise + close
        self.assertEqual(list(branch_issues(nested + instruction(0x1000, close))), [])
        self.assertEqual(list(branch_issues(nested + close + nested)),
                         [(len(nested), "surplus endif (recoverable)")])
        invalid = begin + start + end + begin + otherwise + start + otherwise + elseif + close + end
        self.assertEqual([issue for _, issue in branch_issues(invalid)],
                         ["unclosed if at event boundary", "else without if", "elseif after else"])
        self.assertEqual(list(branch_issues(instruction(25, b"?"))), [(0, "malformed endif")])
        self.assertEqual(list(branch_issues(start)), [(0, "unclosed if")])

    def test_compressed_and_extended(self):
        row = struct.pack("<5I", 0, 0, 197, 1, 0)
        data = b"XXXX" + struct.pack("<HI", 4, len(row)) + b"CTDT\x00\x00" + row
        payload = struct.pack("<I", len(data)) + zlib.compress(data)
        record = struct.pack("<4sIIII", b"INFO", len(payload), 0x40000, 1, 0) + payload
        self.assertEqual(list(records(io.BytesIO(record))), [("INFO", b"CTDT", 197)])


if __name__ == "__main__":
    unittest.main()
