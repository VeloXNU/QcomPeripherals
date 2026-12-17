"""One outstanding synthetic ATT read/echo on the test characteristic."""
import secrets


class RoundTrip:
    def __init__(self):
        self.writes = self.bad = self.completed_reads = 0
        self._next()

    @property
    def verified_bytes(self):
        # Only count complete read/echo pairs. One read may still be in flight.
        if self.bad or not self.writes <= self.completed_reads <= self.writes + 1:
            return 0
        return self.writes * (len(self.value) + len(self.expected))

    def _next(self):
        number = self.writes.to_bytes(4, "little")
        token = secrets.token_bytes(16)
        self.value = number + bytes(range(108)) + token
        self.expected = number + token
        self.served = 0

    def read(self, request, encode):
        # Retain the same value across ATT Read Blob fragments and retries.
        offset = request.offset
        if not 0 <= offset <= self.served or offset > len(self.value):
            self.bad += 1
            request.respond_with_protocol_error(7)
            return
        piece = self.value[offset:offset + request.length]
        request.respond_with_value(encode(piece))
        if self.served < len(self.value) == offset + len(piece):
            self.completed_reads += 1
        self.served = max(self.served, offset + len(piece))

    def write(self, request):
        if request.offset or self.served != len(self.value) or bytes(request.value) != self.expected:
            self.bad += 1
            request.respond_with_protocol_error(0x80)
            return
        request.respond()
        self.writes += 1
        self._next()
