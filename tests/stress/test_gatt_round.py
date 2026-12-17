"""ATT callback fixtures. No radio or OS pairing implied."""
import unittest
from gatt_round import RoundTrip


class Request:
    def __init__(self, offset=0, length=128, value=b""):
        self.offset, self.length, self.value = offset, length, value
        self.response = None

    def respond_with_protocol_error(self, code):
        self.response = code

    def respond_with_value(self, value):
        self.response = value

    def respond(self):
        self.response = True


class Transport(unittest.TestCase):
    def setUp(self):
        self.link = RoundTrip()

    def read(self, offset, length):
        req = Request(offset, length)
        self.link.read(req, bytes)
        return req.response

    def write(self, value, offset=0):
        req = Request(offset, value=value)
        self.link.write(req)
        return req.response

    def test_host_verdict(self):
        self.assertEqual(self.link.verified_bytes, 0)
        data = self.read(0, 128)
        self.assertEqual(self.link.verified_bytes, 0)
        self.write(data[:4] + data[-16:])
        self.assertEqual(self.link.verified_bytes, 148)
        self.read(0, 128)
        self.assertEqual(self.link.verified_bytes, 148)
        self.write(data[:4] + data[-16:])
        self.assertEqual(self.link.verified_bytes, 0)

    def test_fragments(self):
        for seq, mtu in enumerate((22, 32, 128, 512)):
            data = b"".join(self.read(i, mtu) for i in range(0, 128, mtu))
            self.assertEqual(data[:112], seq.to_bytes(4, "little") + bytes(range(108)))
            self.assertEqual(self.read(128, mtu), b"")
            self.assertEqual(self.read(0, mtu), data[:mtu])
            self.assertIs(self.write(data[:4] + data[-16:]), True)
        self.assertEqual((self.link.completed_reads, self.link.writes, self.link.bad), (4, 4, 0))

    def test_missing_fragment_and_replay(self):
        old = self.link.expected
        self.assertEqual(self.write(old), 128)
        self.read(0, 22)
        self.assertEqual(self.read(23, 22), 7)
        self.assertEqual(self.write(old), 128)
        self.read(22, 128)
        self.assertEqual(self.write(old, 1), 128)
        self.assertIs(self.write(old), True)
        self.read(0, 128)
        self.assertEqual(self.write(old), 128)
        self.assertEqual(self.write(old[:4] + self.link.expected[4:]), 128)
        self.assertEqual((self.link.completed_reads, self.link.writes, self.link.bad), (2, 1, 6))


if __name__ == "__main__":
    unittest.main()
