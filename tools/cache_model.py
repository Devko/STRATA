#!/usr/bin/env python3
"""A trace-driven model of the SmplTrek's data caches, for buffers whose layout may fight them.

The emulator has no caches (docs/BUDGET.md), so a layout that thrashes them costs nothing there
and a lot on the unit. This models the C674x as Enaga sets it up (all cache): L1D 32 KiB, 2 ways,
64-byte lines, read-allocate (a store that misses goes to L2); L2 256 KiB, 4 ways, 128-byte lines,
read- and write-allocate, write-back; LRU throughout. It replays the HALL reverb's accesses in the
order strata_hall_passes (dsp/ambientloops.ti.c, the cl6x build) makes them and prints L2's
misses and write-backs a frame, each a DDR round trip, for a line stride:

    python3 tools/cache_model.py              # the shipped stride and a plain 64 KiB one
    python3 tools/cache_model.py 16384 17000  # any strides, in frames
"""
import sys

RING, DIFF_RING, SHIM_RING = 16384, 1024, 8192
LINES = (2903, 3469, 4093, 4723, 5413, 6037, 6763, 7477)   # dsp/ambient.cpp, kHallLines
DIFFUSE = (241, 347, 461, 587)                              # kHallDiffuse
SHIPPED = RING + 1056                                       # STRATA_HALL_STRIDE


class Cache:
    def __init__(self, size, ways, line):
        self.ways, self.line = ways, line
        self.sets = [[] for _ in range(size // (ways * line))]
        self.misses = self.writebacks = 0

    def access(self, addr, write, allocate=True):
        tag = addr // self.line
        entries = self.sets[tag % len(self.sets)]
        for e in entries:
            if e[0] == tag:
                entries.remove(e)
                entries.append(e)
                e[1] = e[1] or write
                return True
        self.misses += 1
        if allocate:
            if len(entries) == self.ways and entries.pop(0)[1]:
                self.writebacks += 1
            entries.append([tag, write])
        return False


def model(stride, frames=48000, size=1.2, mod=0.4):
    l1, l2 = Cache(32768, 2, 64), Cache(262144, 4, 128)

    def read(a):
        if not l1.access(a, False):
            l2.access(a, False)

    def write(a):
        if not l1.access(a, True, allocate=False):
            l2.access(a, True)

    lines = 0x100000
    diffuse = lines + 8 * stride * 4 + 4096
    shimmer = diffuse + 4 * DIFF_RING * 4 + 4096
    reads = [int(x * size + mod * 40) for x in LINES]
    w, phase = 0, 0.0
    for _ in range(0, frames, 32):
        for half in (0, 4):
            for i in range(32):
                wi = (w + i) % RING
                for j in range(half, half + 4):
                    a = (wi - reads[j]) % RING
                    read(lines + (j * stride + a) * 4)
                    read(lines + (j * stride + (a - 1) % RING) * 4)
        for i in range(32):
            write(shimmer + ((w + i) % SHIM_RING) * 4)
        for i in range(32):
            for p in (phase, (phase + 0.5) % 1.0):
                a = (w + i - int(2 + 4096 * (1 - p))) % SHIM_RING
                read(shimmer + a * 4)
                read(shimmer + ((a - 1) % SHIM_RING) * 4)
            phase = (phase + 1 / 4096) % 1.0
        for i in range(32):
            for k in range(4):
                read(diffuse + (k * DIFF_RING + (w + i - DIFFUSE[k]) % DIFF_RING) * 4)
        for i in range(32):
            for k in range(4):
                write(diffuse + (k * DIFF_RING + (w + i) % DIFF_RING) * 4)
            for j in range(8):
                write(lines + (j * stride + (w + i) % RING) * 4)
        w = (w + 32) % RING
    return l2.misses / frames, l2.writebacks / frames


def main():
    strides = [int(a) for a in sys.argv[1:]] or [RING, SHIPPED]
    for s in strides:
        misses, writebacks = model(s)
        print(f"stride {s:6d} frames: L2 misses {misses:5.2f} a frame, write-backs {writebacks:5.2f}")


if __name__ == "__main__":
    main()
