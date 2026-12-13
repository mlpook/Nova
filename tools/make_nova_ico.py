"""Build nova.ico from the generated artwork, without any third-party library.

The generator returns a rounded tile centred on a flat dark canvas with a
watermark in the corner, so this trims to the tile, rounds the corners with
antialiased edges and packs a multi-size ICO with embedded PNG frames.
"""
import os
import struct
import sys
import zlib


def read_png(path):
    with open(path, 'rb') as f:
        data = f.read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise SystemExit('not a png')
    pos, width, height, depth, color = 8, 0, 0, 0, 0
    idat = bytearray()
    while pos < len(data):
        (length,) = struct.unpack('>I', data[pos:pos + 4])
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b'IHDR':
            width, height, depth, color, _, _, interlace = struct.unpack('>IIBBBBB', body)
            if depth != 8 or color not in (2, 6) or interlace != 0:
                raise SystemExit(f'unsupported png depth={depth} color={color} interlace={interlace}')
        elif kind == b'IDAT':
            idat += body
        elif kind == b'IEND':
            break
    channels = 4 if color == 6 else 3
    raw = zlib.decompress(bytes(idat))
    stride = width * channels
    pixels = bytearray(width * height * channels)
    previous = bytearray(stride)
    offset = 0
    for y in range(height):
        filter_type = raw[offset]
        offset += 1
        line = bytearray(raw[offset:offset + stride])
        offset += stride
        if filter_type == 1:
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 0xFF
        elif filter_type == 2:
            for i in range(stride):
                line[i] = (line[i] + previous[i]) & 0xFF
        elif filter_type == 3:
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + ((left + previous[i]) >> 1)) & 0xFF
        elif filter_type == 4:
            for i in range(stride):
                a = line[i - channels] if i >= channels else 0
                b = previous[i]
                c = previous[i - channels] if i >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                predict = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + predict) & 0xFF
        elif filter_type != 0:
            raise SystemExit(f'bad filter {filter_type}')
        pixels[y * stride:(y + 1) * stride] = line
        previous = line
    return width, height, channels, pixels


def write_png(path, width, height, rgba):
    raw = bytearray()
    stride = width * 4
    for y in range(height):
        raw.append(0)
        raw += rgba[y * stride:(y + 1) * stride]

    def chunk(kind, body):
        return (struct.pack('>I', len(body)) + kind + body +
                struct.pack('>I', zlib.crc32(kind + body) & 0xFFFFFFFF))

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(bytes(raw), 9)))
        f.write(chunk(b'IEND', b''))


def main():
    source = sys.argv[1]
    target = sys.argv[2]
    preview = sys.argv[3] if len(sys.argv) > 3 else None
    width, height, channels, pixels = read_png(source)
    print(f'source {width}x{height} channels={channels}')
    # The canvas around the tile is a flat colour; sample a corner for it.
    def at(x, y):
        base = (y * width + x) * channels
        return pixels[base], pixels[base + 1], pixels[base + 2]
    bg = at(2, 2)
    print(f'background {bg}')
    def differs(x, y):
        r, g, b = at(x, y)
        return max(abs(r - bg[0]), abs(g - bg[1]), abs(b - bg[2])) > 10
    left, right, top, bottom = width, -1, height, -1
    # Scan the centre row and column instead of the whole frame: the tile is
    # centred, while the generator watermark sits in a corner and is not
    # connected to it, so it can never inflate the crop.
    for x in range(width):
        if differs(x, height // 2):
            left = x
            break
    for x in range(width - 1, -1, -1):
        if differs(x, height // 2):
            right = x
            break
    for y in range(height):
        if differs(width // 2, y):
            top = y
            break
    for y in range(height - 1, -1, -1):
        if differs(width // 2, y):
            bottom = y
            break
    if right < left or bottom < top:
        raise SystemExit('no tile found')
    side = max(right - left, bottom - top) + 1
    cx = (left + right) // 2
    cy = (top + bottom) // 2
    x0 = cx - side // 2
    y0 = cy - side // 2
    print(f'tile {left},{top}-{right},{bottom} side={side}')
    base = 512
    # Rounded-square mask with a one-pixel antialiased edge, iOS-ish radius.
    radius = base * 0.2237
    inner = base / 2 - radius
    mask = bytearray(base * base)
    for y in range(base):
        for x in range(base):
            px = x + 0.5 - base / 2
            py = y + 0.5 - base / 2
            dx = abs(px) - inner
            dy = abs(py) - inner
            if dx <= 0 or dy <= 0:
                dist = max(dx, dy)
            else:
                dist = (dx * dx + dy * dy) ** 0.5
            cover = radius - dist
            if cover >= 1:
                alpha = 255
            elif cover <= 0:
                alpha = 0
            else:
                alpha = int(cover * 255)
            mask[y * base + x] = alpha
    scaled = []
    for size in (16, 24, 32, 48, 64, 128, 256):
        out = bytearray(size * size * 4)
        step = side / size
        for y in range(size):
            sy0 = int(y0 + y * step)
            sy1 = max(sy0 + 1, int(y0 + (y + 1) * step))
            for x in range(size):
                sx0 = int(x0 + x * step)
                sx1 = max(sx0 + 1, int(x0 + (x + 1) * step))
                rs = gs = bs = al = 0
                count = 0
                for sy in range(sy0, sy1):
                    if sy < 0 or sy >= height:
                        continue
                    row = sy * width
                    for sx in range(sx0, sx1):
                        if sx < 0 or sx >= width:
                            continue
                        p = (row + sx) * channels
                        rs += pixels[p]
                        gs += pixels[p + 1]
                        bs += pixels[p + 2]
                        count += 1
                if not count:
                    continue
                q = (y * size + x) * 4
                out[q] = rs // count
                out[q + 1] = gs // count
                out[q + 2] = bs // count
                # Corner coverage comes from the same rounded mask.
                mx = int((x + 0.5) * base / size)
                my = int((y + 0.5) * base / size)
                out[q + 3] = mask[min(base - 1, my) * base + min(base - 1, mx)]
        scaled.append((size, out))
    if preview:
        size, data = scaled[-1]
        write_png(preview, size, size, data)
        print(f'preview {preview}')
    entries = []
    payload = bytearray()
    offset = 6 + 16 * len(scaled)
    for size, data in scaled:
        png_bytes = bytearray()
        tmp = target + f'.{size}.tmp.png'
        write_png(tmp, size, size, data)
        with open(tmp, 'rb') as f:
            png_bytes += f.read()
        os.remove(tmp)
        header = struct.pack('<BBBBHHII', 0 if size >= 256 else size, 0 if size >= 256 else size,
                             0, 0, 1, 32, len(png_bytes), offset)
        entries.append(header)
        payload += png_bytes
        offset += len(png_bytes)
    with open(target, 'wb') as f:
        f.write(struct.pack('<HHH', 0, 1, len(scaled)))
        for entry in entries:
            f.write(entry)
        f.write(payload)
    print(f'wrote {target} with {len(scaled)} frames, {os.path.getsize(target)} bytes')


if __name__ == '__main__':
    main()
