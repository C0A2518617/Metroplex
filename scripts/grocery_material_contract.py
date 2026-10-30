"""CPU review counterpart of the grocery rev2 authored material contract.

Native UV has V=0 at the image top. Call review_uv before converting to
Blender's (u, 1-v). It does not approximate DX12 lighting or time blending.
"""
PRODUCE_TEXTURE = 144
INTERIOR_TEXTURE = 145
PHOTO_MARKER = 1 << 23
HIGH_BIT_MARKER = 1 << 7
CLEAR_MARKER = 1 << 30


def decode_texture_index(flags, asset, explicit_id=0):
    if explicit_id:
        return explicit_id
    extended = bool(asset & PHOTO_MARKER and asset & HIGH_BIT_MARKER and not asset & CLEAR_MARKER)
    return ((flags >> 24) & 127) | (128 if extended else 0)


def grocery_family(flags, asset):
    texture = decode_texture_index(flags, asset)
    family = (asset >> 24) & 3
    if asset & PHOTO_MARKER:
        if texture == PRODUCE_TEXTURE and family == 3:
            return 'produce'
        if texture == INTERIOR_TEXTURE and family <= 1:
            return 'interior'
    return None


def review_uv(u, v, flags, asset, night=False):
    """Preserve baked produce cells; select the opaque interior's day/night tile."""
    if grocery_family(flags, asset) != 'interior':
        return u, v
    column = (asset >> 24) & 3
    clamp = lambda value: max(.03, min(.97, value))
    return (column + clamp(u)) * .5, ((1 if night else 0) + clamp(v)) * .5


def roughness(flags):
    return ((flags >> 8) & 255) / 255


def emission_strength(flags):
    return ((flags >> 16) & 255) / 255
