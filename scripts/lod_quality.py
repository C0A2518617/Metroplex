"""Deterministic display-pixel comparisons; no background-diluted image score.

Thresholds are engineering acceptance limits, not a universal human JND claim.
Input RGB is the final display-referred capture, including tone mapping.
"""
from dataclasses import dataclass, asdict
import math
import struct
import gzip


class BmpPixels:
    """Lazy RGB access with exact, native byte comparisons of unchanged rows."""
    def __init__(self, data, width, height, offset, stride, step, top_down):
        self.data,self.width,self.height=data,width,height
        self.offset,self.stride,self.step,self.top_down=offset,stride,step,top_down

    def __len__(self):return self.width*self.height

    def row(self, y):
        start=self.offset+(y if self.top_down else self.height-1-y)*self.stride
        return self.data[start:start+self.width*self.step]

    def __getitem__(self, index):
        if isinstance(index,slice):return [self[i] for i in range(*index.indices(len(self)))]
        if index<0:index+=len(self)
        if not 0<=index<len(self):raise IndexError(index)
        y,x=divmod(index,self.width)
        start=self.offset+(y if self.top_down else self.height-1-y)*self.stride+x*self.step
        return self.data[start+2],self.data[start+1],self.data[start]

    def __iter__(self):return (self[i] for i in range(len(self)))


@dataclass(frozen=True)
class Limits:
    mean_rgb: float = 1.0          # 8-bit display code values, foreground union
    p99_rgb: float = 4.0
    maximum_rgb: float = 12.0
    contrast_mass_change: float = 0.5 # contrast-weighted pixels; not geometric alpha
    occupied_pixels_change: float = 1.0
    centroid_shift: float = 0.25 # output pixels
    temporal_p99: float = 4.0    # change of candidate/reference error per frame


def read_bmp(path):
    if path.suffix=='.gz':
        with gzip.open(path,'rb') as stream:data=stream.read(128_000_001)
        if len(data)>128_000_000:raise ValueError('capture too large')
    else:data=path.read_bytes()
    if data[:2] != b'BM' or len(data) < 54:
        raise ValueError('expected an uncompressed BMP capture')
    offset = struct.unpack_from('<I', data, 10)[0]
    header, width, signed_height, planes, bits, compression = struct.unpack_from('<IiiHHI', data, 14)
    if header < 40 or width <= 0 or signed_height == 0 or planes != 1 or bits not in (24, 32) or compression != 0:
        raise ValueError('unsupported BMP layout')
    height = abs(signed_height)
    if width * height > 32_000_000:
        raise ValueError('capture too large')
    stride = ((width * bits + 31) // 32) * 4
    if offset + stride * height > len(data):
        raise ValueError('truncated BMP')
    return width,height,BmpPixels(data,width,height,offset,stride,bits//8,signed_height<0)


def percentile(values, q=.99):
    return sorted(values)[min(len(values)-1, math.ceil(len(values)*q)-1)] if values else 0.


def compare(reference, candidate, background, limits=Limits(), previous_error=None):
    width, height, source = reference
    if candidate[:2] != (width, height) or background[:2] != (width, height):
        raise ValueError('capture dimensions differ')
    target, empty = candidate[2], background[2]
    if any(len(p) != width*height for p in (source, target, empty)):
        raise ValueError('capture pixel count differs')
    errors, weights, indices, signed = [], [[], []], [], {}
    visited=range(width*height)
    if all(isinstance(p,BmpPixels) for p in (source,target,empty)) and source.step==target.step==empty.step:
        changed_rows=[y for y in range(height) if source.row(y)!=empty.row(y) or target.row(y)!=empty.row(y)]
        visited=(y*width+x for y in changed_rows for x in range(width))
    occupied=[0,0]
    for i in visited:
        a,b,bg=source[i],target[i],empty[i]
        # Preserve low-contrast pixels too. Excluding them can hide a thin wire
        # that vanished, and averaging over the full frame hides whole props.
        if a == bg and b == bg:
            continue
        occupied[0]+=a!=bg;occupied[1]+=b!=bg
        error = tuple(b[c]-a[c] for c in range(3))
        errors.append(max(abs(x) for x in error))
        signed[i] = error
        indices.append(i)
        for group, pixel in zip(weights, (a, b)):
            group.append(max(abs(pixel[c]-bg[c]) for c in range(3))/255.)
    totals = [sum(w) for w in weights]
    centroids = []
    for w, total in zip(weights, totals):
        centroids.append((sum((i % width)*v for i, v in zip(indices, w))/total,
                          sum((i // width)*v for i, v in zip(indices, w))/total) if total else None)
    shift = (math.dist(*centroids) if all(c is not None for c in centroids)
             else 0. if centroids[0] == centroids[1] else float('inf'))
    temporal = []
    if previous_error is not None:
        temporal = [max(abs(signed.get(i, (0,0,0))[c]-previous_error.get(i, (0,0,0))[c])
                        for c in range(3)) for i in signed.keys() | previous_error.keys()]
    result = dict(foreground_pixels=len(errors), mean_rgb=sum(errors)/max(1,len(errors)),
                  p99_rgb=percentile(errors), maximum_rgb=max(errors, default=0),
                  contrast_mass_change=abs(totals[0]-totals[1]), centroid_shift=shift,
                  occupied_pixels_change=abs(occupied[0]-occupied[1]),
                  temporal_p99=percentile(temporal), source_contrast_mass=totals[0], candidate_contrast_mass=totals[1])
    result['passed'] = all(math.isfinite(result[k]) and result[k] <= v for k, v in asdict(limits).items())
    return result, signed
