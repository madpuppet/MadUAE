"""Tiny helper for applying MadUAE patches to the vendored WinUAE sources (keeps each file's line endings)."""
import sys
def patch(path, old, new, count=1):
    raw = open(path, 'rb').read().decode('latin-1')
    crlf = '\r\n' in raw
    text = raw.replace('\r\n', '\n')
    n = text.count(old)
    if n != count:
        raise SystemExit(f'{path}: expected {count} match(es), found {n}:\n{old}')
    text = text.replace(old, new)
    if crlf:
        text = text.replace('\n', '\r\n')
    open(path, 'wb').write(text.encode('latin-1'))
