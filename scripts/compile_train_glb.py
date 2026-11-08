"""Compile MTPX GLB mesh data to a bounded, deterministic runtime intermediate.

The runtime intermediate retains nodes, transforms, material parameters, UVs,
normal vectors and embedded images; it never executes code in the input.
"""
from pathlib import Path
import argparse
import json
import struct

HEADER = struct.Struct('<4sII')
COMPONENTS = {5123: ('H', 2), 5125: ('I', 4), 5126: ('f', 4)}
WIDTHS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}


def load_glb(path):
    blob = path.read_bytes()
    if len(blob) < 20:
        raise ValueError('truncated GLB')
    magic, version, size = struct.unpack_from('<4sII', blob)
    if magic != b'glTF' or version != 2 or size != len(blob):
        raise ValueError('invalid GLB header')
    offset = 12
    chunks = {}
    while offset < len(blob):
        if offset + 8 > len(blob): raise ValueError('truncated chunk header')
        length, kind = struct.unpack_from('<II', blob, offset); offset += 8
        if offset + length > len(blob) or kind in chunks: raise ValueError('invalid chunk')
        chunks[kind] = blob[offset:offset + length]; offset += length
    doc = json.loads(chunks[0x4e4f534a])
    data = chunks.get(0x004e4942, b'')
    if len(doc.get('buffers', [])) != 1 or doc['buffers'][0].get('byteLength', 0) > len(data):
        raise ValueError('expected one embedded buffer')
    return doc, data


def accessor(doc, data, number):
    a = doc['accessors'][number]
    if 'sparse' in a or a.get('normalized') or a.get('type') not in WIDTHS or a.get('componentType') not in COMPONENTS:
        raise ValueError('unsupported accessor')
    v = doc['bufferViews'][a['bufferView']]
    if v.get('buffer', 0) != 0: raise ValueError('external buffer')
    code, size = COMPONENTS[a['componentType']]; width = WIDTHS[a['type']]
    stride = v.get('byteStride', width * size)
    count = a['count']; start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    end = start + (count - 1) * stride + width * size if count else start
    view_end = v.get('byteOffset', 0) + v['byteLength']
    if count > 10_000_000 or stride < width * size or start < 0 or end > view_end or end > len(data):
        raise ValueError('accessor outside buffer view')
    unpack = struct.Struct('<' + code * width)
    return [unpack.unpack_from(data, start + i * stride) for i in range(count)]


def compile_file(source, target):
    doc, data = load_glb(source)
    objects = []
    chunks = bytearray()
    for node in doc.get('nodes', []):
        if 'mesh' not in node: continue
        entry = {'name': node.get('name', ''), 'translation': node.get('translation', [0, 0, 0]),
                 'rotation': node.get('rotation', [0, 0, 0, 1]), 'scale': node.get('scale', [1, 1, 1]),
                 'extras': node.get('extras', {}), 'primitives': []}
        for primitive in doc['meshes'][node['mesh']]['primitives']:
            if primitive.get('mode', 4) != 4: raise ValueError('non-triangle primitive')
            attrs = primitive['attributes']
            pos = accessor(doc, data, attrs['POSITION']); normals = accessor(doc, data, attrs['NORMAL'])
            uv = accessor(doc, data, attrs['TEXCOORD_0']) if 'TEXCOORD_0' in attrs else [(0.0, 0.0)] * len(pos)
            indices = accessor(doc, data, primitive['indices'])
            if len(pos) != len(normals) or len(pos) != len(uv) or len(indices) % 3:
                raise ValueError('inconsistent primitive')
            begin = len(chunks)
            for p, n, t in zip(pos, normals, uv): chunks.extend(struct.pack('<8f', *p, *n, *t))
            index_start = len(chunks)
            for (index,) in indices:
                if index >= len(pos): raise ValueError('index outside vertex array')
                chunks.extend(struct.pack('<I', index))
            entry['primitives'].append({'vertices': len(pos), 'indices': len(indices),
                'vertex_offset': begin, 'index_offset': index_start, 'material': primitive.get('material', -1)})
        objects.append(entry)
    images = []
    for image in doc.get('images', []):
        view = doc['bufferViews'][image['bufferView']]
        start, size = view.get('byteOffset', 0), view['byteLength']
        if view.get('buffer', 0) != 0 or start + size > len(data): raise ValueError('invalid image buffer')
        offset = len(chunks); chunks.extend(data[start:start + size])
        images.append({'name': image.get('name', ''), 'mime': image.get('mimeType', ''), 'offset': offset, 'size': size})
    metadata = json.dumps({'nodes': objects, 'materials': doc.get('materials', []),
        'textures': doc.get('textures', []), 'images': images}, separators=(',', ':'), ensure_ascii=False).encode('utf-8')
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(HEADER.pack(b'MTG1', len(metadata), len(chunks)) + metadata + chunks)
    return len(objects), len(images), len(chunks)


def write_native(intermediate, destination, texture_ids=None):
    """Convert the checked GLB intermediate into a little-endian runtime file."""
    raw = intermediate.read_bytes()
    magic, meta_len, data_len = HEADER.unpack_from(raw)
    if magic != b'MTG1' or 12 + meta_len + data_len != len(raw):
        raise ValueError('invalid intermediate')
    meta = json.loads(raw[12:12 + meta_len]); data = raw[12 + meta_len:]
    out = bytearray(struct.pack('<4sIII', b'MTN2', len(meta['materials']), len(meta['images']), len(meta['nodes'])))
    def string(value):
        encoded=value.encode('utf-8')
        if len(encoded)>65535: raise ValueError('name too long')
        out.extend(struct.pack('<H',len(encoded))); out.extend(encoded)
    for m in meta['materials']:
        pbr=m.get('pbrMetallicRoughness', {})
        string(m.get('name',''))
        texture=pbr.get('baseColorTexture',{}).get('index',-1)
        image=meta['textures'][texture].get('source',-1) if texture>=0 else -1
        out.extend(struct.pack('<4f2fi',*pbr.get('baseColorFactor',[1,1,1,1]),
            pbr.get('metallicFactor',1),pbr.get('roughnessFactor',1),image))
        emissive = m.get('emissiveFactor', [0, 0, 0])
        strength = m.get('extensions', {}).get('KHR_materials_emissive_strength', {}).get('emissiveStrength', 1)
        cutoff = m.get('alphaCutoff', .5) if m.get('alphaMode') == 'MASK' else .30 if m.get('alphaMode') == 'BLEND' and image >= 0 else 0
        out.extend(struct.pack('<2f', max(emissive) * strength, cutoff))
    for image in meta['images']:
        string(image['name']); string(image['mime'])
        start,size=image['offset'],image['size']
        out.extend(struct.pack('<I', 0 if texture_ids is None else texture_ids.get(image['name'], 0)))
        if texture_ids is not None:
            size = 0
        out.extend(struct.pack('<I',size)); out.extend(data[start:start+size])
    for node in meta['nodes']:
        string(node['name'])
        out.extend(struct.pack('<10fI', *node['translation'], *node['rotation'], *node['scale'], len(node['primitives'])))
        for p in node['primitives']:
            out.extend(struct.pack('<iII',p['material'],p['vertices'],p['indices']))
            out.extend(data[p['vertex_offset']:p['vertex_offset']+p['vertices']*32])
            out.extend(data[p['index_offset']:p['index_offset']+p['indices']*4])
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path); parser.add_argument('target', type=Path)
    parser.add_argument('--native', type=Path)
    args = parser.parse_args()
    print('nodes/images/binary bytes:', *compile_file(args.source, args.target))
    if args.native: write_native(args.target, args.native)

if __name__ == '__main__': main()
