"""Read a remote ZIP lazily with HTTP range requests (no full download).
Usage as module: RemoteFile(url) -> zipfile.ZipFile(RemoteFile(url)).
CLI: python3 -I scripts/plateau/remote_zip.py <url> [list | extract <name> <dir>]"""
import io, sys, urllib.request, zipfile

class RemoteFile(io.RawIOBase):
    def __init__(self, url, block=1 << 20):
        self.url, self.pos, self.block = url, 0, block
        req = urllib.request.Request(url, method='HEAD')
        with urllib.request.urlopen(req) as r: self.size = int(r.headers['Content-Length'])
        self.cache = (0, b'')
    def seekable(self): return True
    def readable(self): return True
    def tell(self): return self.pos
    def seek(self, off, whence=0):
        self.pos = off if whence == 0 else self.pos + off if whence == 1 else self.size + off
        return self.pos
    def _get(self, start, end):
        req = urllib.request.Request(self.url, headers={'Range': f'bytes={start}-{end}'})
        with urllib.request.urlopen(req) as r: return r.read()
    def read(self, n=-1):
        if n < 0 or self.pos + n > self.size: n = self.size - self.pos
        if n <= 0: return b''
        cs, cd = self.cache
        if cs <= self.pos and self.pos + n <= cs + len(cd):
            out = cd[self.pos - cs:self.pos - cs + n]
        else:
            want = max(n, self.block); end = min(self.size - 1, self.pos + want - 1)
            data = self._get(self.pos, end)
            self.cache = (self.pos, data); out = data[:n]
        self.pos += len(out); return out
    def readinto(self, b):
        d = self.read(len(b)); b[:len(d)] = d; return len(d)

if __name__ == '__main__':
    z = zipfile.ZipFile(RemoteFile(sys.argv[1]))
    if len(sys.argv) < 3 or sys.argv[2] == 'list':
        for i in z.infolist(): print(i.file_size, i.compress_size, i.filename)
    else: z.extract(sys.argv[3], sys.argv[4])
