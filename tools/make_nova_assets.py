"""Derive every Nova brand asset from the single generated master.

Two families come out of the same artwork:
  * the white mark used inside the island, lifted from the star itself so the
    silhouette matches the tile exactly;
  * the rounded tile used by the notification identity package.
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
    out = bytearray(width * height * channels)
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
        out[y * stride:(y + 1) * stride] = line
        previous = line
    return width, height, channels, out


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


def tile_bounds(width, height, channels, pixels):
    """Centre row/column scan: the tile is centred, the watermark is a corner
    blob that is not connected to it and must never reach the crop."""
    def at(x, y):
        base = (y * width + x) * channels
        return pixels[base], pixels[base + 1], pixels[base + 2]
    bg = at(2, 2)
    def differs(x, y):
        r, g, b = at(x, y)
        return max(abs(r - bg[0]), abs(g - bg[1]), abs(b - bg[2])) > 10
    left = next(x for x in range(width) if differs(x, height // 2))
    right = next(x for x in range(width - 1, -1, -1) if differs(x, height // 2))
    top = next(y for y in range(height) if differs(width // 2, y))
    bottom = next(y for y in range(height - 1, -1, -1) if differs(width // 2, y))
    side = max(right - left, bottom - top) + 1
    cx = (left + right) // 2
    cy = (top + bottom) // 2
    return cx - side // 2, cy - side // 2, side


def nearest_box(x0, y0, side, width, height, channels, pixels, size, alpha_fn):
    """Box-filter down to `size`, averaging both colour and the coverage that
    alpha_fn derives. Callers that want a flat white silhouette overwrite the
    colour afterwards."""
    out = bytearray(size * size * 4)
    step = side / size
    for y in range(size):
        sy0 = max(0, int(y0 + y * step))
        sy1 = min(height, max(sy0 + 1, int(y0 + (y + 1) * step)))
        for x in range(size):
            sx0 = max(0, int(x0 + x * step))
            sx1 = min(width, max(sx0 + 1, int(x0 + (x + 1) * step)))
            count = rs = gs = bs = alpha_sum = 0
            for sy in range(sy0, sy1):
                row = sy * width
                for sx in range(sx0, sx1):
                    p = (row + sx) * channels
                    r, g, b = pixels[p], pixels[p + 1], pixels[p + 2]
                    rs += r
                    gs += g
                    bs += b
                    alpha_sum += alpha_fn(r, g, b)
                    count += 1
            if not count:
                continue
            q = (y * size + x) * 4
            out[q] = rs // count
            out[q + 1] = gs // count
            out[q + 2] = bs // count
            out[q + 3] = alpha_sum // count
    return out


def main():
    source, outdir = sys.argv[1], sys.argv[2]
    width, height, channels, pixels = read_png(source)
    x0, y0, side = tile_bounds(width, height, channels, pixels)
    print(f'tile {x0},{y0} side={side}')

    # --- white mark: alpha from how close a pixel is to pure white ----------
    # The tile's top specular band is a light blue (min channel well under 200),
    # so a high threshold isolates the star without picking up the highlight.
    def white_alpha(r, g, b):
        low = min(r, g, b)
        if low <= 200:
            return 0
        return min(255, (low - 200) * 255 // 55)

    # Tight bounds of the star, so the mark fills its box like the old one did.
    left, right, top, bottom = side, -1, side, -1
    for y in range(side):
        sy = y0 + y
        if sy < 0 or sy >= height:
            continue
        row = sy * width
        for x in range(side):
            sx = x0 + x
            if sx < 0 or sx >= width:
                continue
            p = (row + sx) * channels
            if white_alpha(pixels[p], pixels[p + 1], pixels[p + 2]) > 24:
                left = min(left, x)
                right = max(right, x)
                top = min(top, y)
                bottom = max(bottom, y)
    if right < left:
        raise SystemExit('star not found')
    pad = int(max(right - left, bottom - top) * 0.04) + 2
    mark_side = max(right - left, bottom - top) + 1 + 2 * pad
    mx = x0 + (left + right) // 2 - mark_side // 2
    my = y0 + (top + bottom) // 2 - mark_side // 2
    print(f'star {left},{top}-{right},{bottom} mark_side={mark_side}')
    mark = nearest_box(mx, my, mark_side, width, height, channels, pixels, 256, white_alpha)
    for i in range(3, len(mark), 4):
        mark[i - 3] = mark[i - 2] = mark[i - 1] = 255
    write_png(os.path.join(outdir, 'nova-mark-white.png'), 256, 256, mark)
    print('wrote nova-mark-white.png')

    # --- rounded tile for the notification identity package -----------------
    radius_ratio = 0.2237

    def tile(size, name):
        def opaque(r, g, b):
            return 255
        data = bytearray(nearest_box(x0, y0, side, width, height, channels, pixels, size, opaque))
        inner = size / 2 - size * radius_ratio
        radius = size * radius_ratio
        for y in range(size):
            for x in range(size):
                px = x + 0.5 - size / 2
                py = y + 0.5 - size / 2
                dx = abs(px) - inner
                dy = abs(py) - inner
                dist = max(dx, dy) if (dx <= 0 or dy <= 0) else (dx * dx + dy * dy) ** 0.5
                cover = radius - dist
                alpha = 255 if cover >= 1 else (0 if cover <= 0 else int(cover * 255))
                q = (y * size + x) * 4
                data[q + 3] = min(data[q + 3], alpha)
        write_png(os.path.join(outdir, name), size, size, data)
        print(f'wrote {name} ({size})')

    tile(150, 'Square150x150Logo.png')
    tile(50, 'StoreLogo.png')
    tile(44, 'Square44x44Logo.png')
    tile(256, 'nova-256.png')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
