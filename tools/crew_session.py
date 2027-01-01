"""One private, synchronous Wasm policy child for a single admission."""
import os
import secrets
import select
import struct
import subprocess
import time


class Stopped(Exception):
    """The launcher's cancellation or admission deadline won the race."""


class Session:
    def __init__(self, bridge, stopped):
        self.stopped = stopped
        self.child = subprocess.Popen(["node", str(bridge), "--session"],
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                      bufsize=0, close_fds=True)

    def close(self):
        # Called outside the pool gate, even after a protocol error.
        self.child.stdin.close()
        try:
            try:
                code = self.child.wait(timeout=.2)
            except subprocess.TimeoutExpired:
                self.child.kill()
                self.child.wait(timeout=2)
                return False
            return code == 0 and self.child.stdout.read(1) == b""
        finally:
            self.child.stdout.close()

    def load(self, module):
        os.set_blocking(self.child.stdin.fileno(), False)
        os.set_blocking(self.child.stdout.fileno(), False)
        if self.exchange(module) != 0:
            raise ValueError("Wasm policy did not become ready")

    def exchange(self, payload):
        # A fresh cookie also protects against a delayed duplicate reply.
        cookie = secrets.token_bytes(8)
        pending = memoryview(cookie + struct.pack("<I", len(payload)) + payload)
        writer, reader = self.child.stdin.fileno(), self.child.stdout.fileno()
        poll = select.poll()
        poll.register(reader, select.POLLIN)
        poll.register(writer, select.POLLOUT)
        end = time.monotonic() + 10
        while True:
            if self.stopped():
                raise Stopped()
            if time.monotonic() >= end:
                raise TimeoutError("Wasm policy timed out")
            for fd, flags in poll.poll(25):
                if flags & (select.POLLERR | select.POLLHUP | select.POLLNVAL):
                    raise ValueError("lost Wasm policy child")
                if fd == writer:
                    pending = pending[os.write(writer, pending):]
                    if not pending:
                        poll.unregister(writer)
                else:
                    # The bridge sends a single atomic 12-byte pipe write.
                    reply = os.read(reader, 13)
                    if (pending or len(reply) != 12 or reply[:8] != cookie
                            or self.child.poll() is not None):
                        raise ValueError("invalid Wasm policy reply")
                    if self.stopped():
                        raise Stopped()
                    return struct.unpack_from("<i", reply, 8)[0]

    def __call__(self, args):
        if args[0] == "--choose-ranges":
            values = [-11, *map(int, args[1:])]
        else:
            values = list(map(int, args))
        return self.exchange(struct.pack(f"<{len(values)}q", *values))
