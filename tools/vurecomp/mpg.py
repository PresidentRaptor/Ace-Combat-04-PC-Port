"""Find a game's VU1 microprograms in its memory image.

The EE uploads a microprogram as VIF packets: an MPG code (its number of
instruction pairs and the micro memory address they go to), then the pairs.  A
program longer than 256 pairs is several MPGs, each starting where the last one
ended.  Running this over the image needs no census of a live game, so the
build can do it.
"""
from vurecomp import vudec
from vurecomp.cfg import build_cfg

MICRO_SIZE = 0x4000


def blocks(image):
    """(file offset, micro address, bytes) for everything shaped like an MPG."""
    # MPG data starts on a 64-bit boundary, so its code is the word before one
    for pos in range(4, len(image) - 3, 8):
        if image[pos + 3] & 0x7F != 0x4A:
            continue
        size = (image[pos + 2] or 256) * 8
        addr = int.from_bytes(image[pos:pos + 2], "little") * 8
        if addr + size <= MICRO_SIZE and pos + 4 + size <= len(image):
            yield pos, addr, image[pos + 4:pos + 4 + size]


def chains(image):
    """Programs loaded from address 0, their consecutive MPGs joined."""
    out, end = [], None
    for pos, addr, data in blocks(image):
        if out and addr and addr == len(out[-1]) and pos - end <= 16:
            out[-1] += data
            end = pos + 4 + len(data)
        elif addr == 0:
            out.append(bytearray(data))
            end = pos + 4 + len(data)
    return [bytes(c) for c in out]


def looks_like_code(code, cfg):
    """Every reachable instruction decodes, and every path ends in an E bit, a
    branch or a jump: nothing runs off the end of what was found."""
    if not cfg.blocks:
        return False
    for blk in cfg.blocks.values():
        for pc in blk.pairs:
            pair = code[pc]
            if pair.upper.kind == "bad" or (
                    pair.lower is not None and pair.lower.kind == "bad"):
                return False
        last = code[blk.pairs[-1]]
        if last.pc + 8 not in code and not (
                blk.indirect or blk.succs or
                any(code[pc].ebit for pc in blk.pairs)):
            return False
    return any(p.ebit for p in code.values())


def manifest(image):
    """The same shape as a census manifest.  A program is entered at 0 (MSCAL)
    or where an earlier run stopped (MSCNT: the pair after an E bit's delay
    slot).  Entries missed here only fall back to the interpreter."""
    programs, seen = [], set()
    for data in chains(image):
        if data in seen:
            continue
        seen.add(data)
        micro = data + bytes(MICRO_SIZE - len(data))
        code = vudec.decode_image(micro, 0, len(data))
        entries = [0] + sorted(pc + 16 for pc, p in code.items()
                               if p.ebit and pc + 16 in code)
        cfg = build_cfg(code, entries)
        if not looks_like_code(code, cfg):
            continue
        programs.append({
            "crc": "img%02d" % len(programs), "bytes_": micro,
            "code_lo": 0, "code_hi": len(data),
            "instructions": cfg.reachable_pairs,
            "entries": [{"pc": pc, "count": 1} for pc in entries],
        })
    return {"programs": programs, "weight": "the reachable microcode found"}
