"""Finding VU1 microprograms in a memory image (tools/vurecomp/mpg.py), with synthetic microcode."""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from vurecomp import mpg
from vurecomp.emit import emit_program, signature

UP_NOP, LO_NOP, E = 0x000002FF, 0x8000033C, 0x40000000


def pair(lo=LO_NOP, up=UP_NOP):
    return struct.pack('<II', lo, up)


def packet(addr, pairs):
    data = b''.join(pairs)
    return struct.pack('<II', 0, 0x4A000000 | ((len(pairs) & 255) << 16) | (addr // 8)) + data


# 300 pairs in two MPGs: E bits at 0 and at the end, each with its delay slot
body = [pair(up=UP_NOP | E), pair()] + [pair() for _ in range(296)] + [pair(up=UP_NOP | E), pair()]
image = b'\0' * 64 + packet(0, body[:256]) + packet(256 * 8, body[256:]) + b'\0' * 64
# the same shape with no E bit runs off its end and must be refused
image += packet(0, [pair() for _ in range(8)]) + b'\0' * 64

man = mpg.manifest(image)
assert len(man['programs']) == 1, len(man['programs'])
prog = man['programs'][0]
assert prog['code_hi'] == 300 * 8
assert prog['bytes_'][:300 * 8] == b''.join(body)
assert [e['pc'] for e in prog['entries']] == [0, 16]

text, _, reach, words, _ = emit_program(prog['crc'], prog['bytes_'], [0, 16], 0, 300 * 8)
assert len(reach) == 300
assert signature(words) != signature(words[:-1] + [(LO_NOP, UP_NOP | E)])
assert not mpg.manifest(b'\0' * 4096)['programs']
print('PASS: MPG chains joined, MSCNT entries found, run-off code refused, signatures differ')
