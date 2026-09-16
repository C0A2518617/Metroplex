"""Read-only minidump stack scan (candidate return addresses, not an unwind)."""
import collections
import pathlib
import struct
import sys
import re
import bisect

data = pathlib.Path(sys.argv[1]).read_bytes()
symbols = []
if len(sys.argv) > 2:
    for line in pathlib.Path(sys.argv[2]).read_text().splitlines():
        match = re.match(r'\s+[0-9a-f]+:[0-9a-f]+\s+(\S+)\s+([0-9a-f]{16})\s', line)
        if match:
            symbols.append((int(match[2], 16) - 0x140000000, match[1]))
    symbols.sort()
def unpack(fmt, offset):
    return struct.unpack_from('<' + fmt, data, offset)
count, directory = unpack('II', 8)
streams = {}
for index in range(count):
    kind, size, offset = unpack('III', directory + index * 12)
    streams[kind] = offset
modules = []
offset = streams[4]
for index in range(unpack('I', offset)[0]):
    record = offset + 4 + 108 * index
    base, size = unpack('QI', record)
    name_rva = unpack('I', record + 20)[0]
    name = data[name_rva + 4:name_rva + 4 + unpack('I', name_rva)[0]].decode('utf-16-le')
    modules.append((base, size, name))
exception = streams[6]
thread_id = unpack('I', exception)[0]
context = unpack('I', exception + 164)[0]
rsp = unpack('Q', context + 152)[0]
rip = unpack('Q', context + 248)[0]
print('exception', hex(unpack('I', exception + 8)[0]), 'thread', thread_id, 'rip', hex(rip), 'rsp', hex(rsp))
offset = streams[3]
for index in range(unpack('I', offset)[0]):
    record = offset + 4 + 48 * index
    if unpack('I', record)[0] != thread_id:
        continue
    start, size, rva = unpack('QII', record + 24)
    hits = []
    for pos in range(max(0, rsp - start), size - 7, 8):
        value = unpack('Q', rva + pos)[0]
        for base, length, name in modules:
            if base <= value < base + length and name.lower().endswith('metroplex.exe'):
                hits.append((pos, value - base))
    print('stack bytes', size, 'exe candidate count', len(hits))
    print('top candidates', [(hex(p), hex(v)) for p, v in hits[:60]])
    print('frequent offsets', [(hex(v), n) for v, n in collections.Counter(v for _, v in hits).most_common(20)])
    if symbols:
        for pos, value in hits[:60]:
            idx = bisect.bisect_right(symbols, (value, chr(0x10ffff))) - 1
            if idx >= 0:
                address, name = symbols[idx]
                print(hex(pos), hex(value), name, '+', hex(value - address))
