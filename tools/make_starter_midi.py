"""Write original two-bar GHOVLZ starter clips into a portable staging folder."""
from pathlib import Path
import struct
import sys

PPQ = 960
STEP = PPQ // 4
END = 32 * STEP


def vlq(value):
    data = [value & 127]
    while value >= 128:
        value >>= 7
        data.insert(0, 128 | (value & 127))
    return bytes(data)


def save(folder, title, bpm, notes, drums=False):
    channel = 9 if drums else 0
    name = title.encode("ascii")
    body = bytearray(b"\x00\xff\x03" + vlq(len(name)) + name)
    body += b"\x00\xff\x51\x03" + round(60000000 / bpm).to_bytes(3, "big")
    body += b"\x00\xff\x58\x04\x04\x02\x18\x08"
    events = []
    for step, key, length, vel in notes:
        start = round(step * STEP)
        end = min(END, start + round(length * STEP))
        assert 0 <= start < end and 0 <= key <= 127 and 1 <= vel <= 127
        events.extend([(start, 0x90 | channel, key, vel), (end, 0x80 | channel, key, 0)])
    last = 0
    for tick, status, key, vel in sorted(events):
        body += vlq(tick - last) + bytes([status, key, vel])
        last = tick
    body += vlq(END - last) + b"\xff\x2f\x00"
    data = struct.pack(">4sIHHH4sI", b"MThd", 6, 0, 1, PPQ, b"MTrk", len(body))
    (folder / (title + ".mid")).write_bytes(data + body)


def build(folder):
    folder.mkdir(exist_ok=True, parents=True)
    gm = (36, 38, 42, 46, 48, 41, 49, 51)
    halpern = (24, 26, 47, 53, 33, 37, 62, 72)

    def beat(name, bpm, kick, snare, hats, opens, accents, mapping=gm):
        hits = []
        for pad, steps, level in [(0, kick, 118), (1, snare, 114), (2, hats, 86), (3, opens, 92)]:
            for i, step in enumerate(steps):
                hits.append((step, mapping[pad], .35, level - (i % 2) * (18 if pad == 2 else 6)))
        for step, pad, level in accents:
            hits.append((step, mapping[pad], .45, level))
        save(folder, name, bpm, hits, True)

    backbeat = [4, 12, 20, 28]
    beat("Rock - Open Road", 118, [0, 3, 8, 10, 16, 18, 23, 26, 30], backbeat,
         [*range(2, 14, 2), *range(16, 28, 2)], [14, 28], [(0, 6, 107), (30, 4, 89), (31, 5, 105)])
    beat("MM Halpern - Double Kick", 162, [0, 1, 2, 3, 6, 8, 9, 11, 14, 15, 16, 17, 18, 19, 22, 23, 24, 26],
         backbeat, range(2, 16, 2), [16], [(0, 6, 112), (20, 7, 92), (24, 7, 89), (29, 4, 100), (30, 5, 107), (31, 5, 116)], halpern)
    beat("MM Halpern - Half Time", 140, [0, 3, 6, 10, 11, 16, 19, 22, 26, 30], [8, 24],
         range(2, 14, 2), [14], [(0, 6, 118), (16, 6, 109), (20, 7, 79), (24, 7, 87), (28, 4, 99), (31, 5, 109)], halpern)
    beat("Trap - Hat Rolls", 144, [0, 6, 9, 15, 18, 21, 26, 30], [8, 24],
         [*range(0, 14, 2), 14, 14.5, 15, 15.5, 16, 18, 22, 24, 26, 28, 29, 30, 30.5, 31, 31.5], [20], [(23, 1, 41)])
    beat("Warehouse - Four Floor", 136, range(0, 32, 4), backbeat,
         [i + .16 for i in range(1, 32, 2)], range(2, 32, 4), [(0, 6, 104), (27, 1, 47), (31, 1, 64)])
    beat("DnB - Broken Step", 174, [0, 10, 16, 19, 26], backbeat, range(0, 32, 2), [7, 23],
         [(6, 1, 42), (9, 1, 57), (15, 1, 60), (22, 1, 41), (29, 4, 68), (31, 5, 89)])
    save(folder, "808 - Glide F minor", 144, [(0, 29, 5, 114), (6, 29, 2, 104), (9, 32, 4, 111),
         (12, 44, 1.5, 98), (15, 29, 5, 119), (21, 36, 3, 103), (23, 48, 1.5, 97),
         (26, 32, 3, 108), (30, 29, 2, 112)])
    save(folder, "Bass - Offbeat F minor", 128,
         [(4*i+2, key, 1.7, 112-i%3*7) for i, key in enumerate([29, 29, 41, 32, 37, 37, 36, 39])])
    for title, tempo, starts, length in [("Rave - Lift Stabs", 142, [0, 3, 6, 10, 14, 16, 19, 22, 27, 30], 1.3),
                                         ("Pad - Midnight", 100, [0, 8, 16, 24], 7.8)]:
        chords = [(53, 60, 68, 75), (49, 56, 65, 72), (56, 63, 72, 75), (51, 58, 67, 72)]
        save(folder, title, tempo, [(step, key, length, 99-i*6) for step in starts
                                   for i, key in enumerate(chords[step//8])])
    save(folder, "Arp - Glass F minor", 120,
         [(i, [53, 60, 65, 68, 72, 68, 65, 60][i%8] + [0, -4, 3, -2][i//8],
           .8, 100-i%4*8) for i in range(32)])
    save(folder, "Lead - Night Drive", 128, [(i, key, length, 91+i%11) for i, key, length in
         [(0, 72, 3), (3, 75, 2), (6, 77, 5), (12, 80, 1), (14, 79, 3),
          (18, 75, 2), (20, 72, 2), (23, 70, 3), (27, 68, 1), (29, 65, 3)]])


if __name__ == "__main__":
    build(Path(sys.argv[1]))
