"""Local stall checks for make build/game-video."""
import struct
import subprocess as sp
import time
import unittest


class HostTimeout(unittest.TestCase):
    def host(self, pipesize=-1):
        host = sp.Popen(["build/game-video", "host", "libx264"],
                        stdin=sp.PIPE, stdout=sp.PIPE, stderr=sp.PIPE, pipesize=pipesize)
        self.addCleanup(host.communicate)
        self.addCleanup(host.kill)
        return host

    def check_timeout(self, host, start, message):
        self.assertEqual(host.wait(timeout=6 - (time.monotonic() - start)), 1)
        self.assertIn(message, host.stderr.read())
        self.assertGreater(time.monotonic() - start, 4.5)

    def test_keys_without_ack(self):
        host = self.host()
        for _ in range(3):
            size, code = struct.unpack("!II", host.stdout.read(8))
            self.assertEqual(len(host.stdout.read(size)), size)
        start = time.monotonic()
        for key in range(1, 5):
            time.sleep(0.5)
            host.stdin.write(bytes([key]))
            host.stdin.flush()
        self.check_timeout(host, start, b"viewer stalled")

    def test_blocked_output(self):
        host = self.host(pipesize=4096)
        self.assertEqual(len(host.stdout.read(8)), 8)
        self.check_timeout(host, time.monotonic(), b"video write timed out")


if __name__ == "__main__":
    unittest.main()
