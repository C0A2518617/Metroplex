"""Shared source-side texture dimensions and stable-ID ordering contract."""
from pathlib import Path


def read_texture_manifest(path: Path):
    rows = []
    ids = set()
    for number, text in enumerate(path.read_text(encoding='utf-8-sig').splitlines(), 1):
        if not text or text.startswith('#'):
            continue
        row = text.split('|')
        if len(row) not in (8, 9) or row[0] != 'texture':
            raise ValueError(f'invalid texture manifest row {number}')
        texture_id = int(row[1])
        if texture_id <= 0 or texture_id >= (1 << 64) - 1 or texture_id in ids:
            raise ValueError(f'invalid or duplicate texture ID at row {number}')
        dimension = int(row[8]) if len(row) == 9 else 512
        if dimension not in (512, 1024, 2048):
            raise ValueError(f'texture resident dimension must be 512, 1024 or 2048 at row {number}')
        ids.add(texture_id)
        rows.append((texture_id, row, dimension))
    if not rows:
        raise ValueError('empty texture manifest')
    return sorted(rows, key=lambda item: item[0])
