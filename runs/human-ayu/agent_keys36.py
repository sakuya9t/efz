"""An agent file with some header keys changed: setkeys.py IN OUT key=value ... (key= removes it)."""
import struct, sys
src, dst, *pairs = sys.argv[1:]
data = open(src, 'rb').read()
assert data[:8] == b'EFZAGENT'
fmt, size = struct.unpack_from('<II', data, 8)
lines = data[16:16 + size].decode('utf-8').split('\n')
want = dict(p.split('=', 1) for p in pairs)
out, seen = [], set()
for line in lines:
    k = line.split('=', 1)[0] if '=' in line else None
    if k in want:
        seen.add(k)
        if want[k] != '':
            out.append(f'{k}={want[k]}')
    else:
        out.append(line)
tail = [f'{k}={v}' for k, v in want.items() if k not in seen and v != '']
if tail:
    at = len(out) - 1 if out and out[-1] == '' else len(out)
    out[at:at] = tail
text = '\n'.join(out).encode('utf-8')
open(dst, 'wb').write(data[:8] + struct.pack('<II', fmt, len(text)) + text + data[16 + size:])
print(dst, {k: want[k] for k in want})
