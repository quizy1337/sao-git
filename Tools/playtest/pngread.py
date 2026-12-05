"""Минимальное чтение PNG без внешних библиотек (в питоне Unreal нет Pillow).

Скриншоты PlaytestRig пишет 8-битный RGB/RGBA PNG с фильтрами 0..4 — этого
достаточно. Используется сценариями, которым нужно мерить картинку (позиция
плашки HUD, цвет полосы), а не только читать логи.
"""
import struct
import zlib


def read_png(path):
    """PNG (8 бит, RGB/RGBA) -> (width, height, channels, bytes)."""
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("не PNG: %s" % path)
    pos = 8
    width = height = 0
    color = 0
    idat = b""
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, _depth, color = struct.unpack(">IIBB", chunk[:10])
        elif ctype == b"IDAT":
            idat += chunk
        elif ctype == b"IEND":
            break
    channels = {0: 1, 2: 3, 4: 2, 6: 4}[color]
    stride = width * channels
    raw = zlib.decompress(idat)
    out = bytearray(height * stride)
    prev = bytearray(stride)
    i = 0
    for y in range(height):
        ftype = raw[i]
        i += 1
        line = bytearray(raw[i:i + stride])
        i += stride
        if ftype == 1:
            for x in range(channels, stride):
                line[x] = (line[x] + line[x - channels]) & 255
        elif ftype == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 255
        elif ftype == 3:
            for x in range(stride):
                left = line[x - channels] if x >= channels else 0
                line[x] = (line[x] + ((left + prev[x]) >> 1)) & 255
        elif ftype == 4:
            for x in range(stride):
                a = line[x - channels] if x >= channels else 0
                b = prev[x]
                c = prev[x - channels] if x >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pred) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return width, height, channels, bytes(out)


def green_bar_bbox(path, min_g=110, dominance=70):
    """
    Ограничивающий прямоугольник ярко-зелёной полосы HP (g >> r и g >> b).

    Полоса — самый контрастный «свой» объект плашки, поэтому по ней удобно
    мерить, стоит ли HUD на месте в кадре: листва города в кадр плашки не
    попадает, а фильтр по доминированию зелёного её отсекает.
    """
    width, height, channels, pix = read_png(path)
    x_min = y_min = 1 << 30
    x_max = y_max = -1
    count = 0
    for y in range(0, height, 2):
        row = y * width * channels
        for x in range(0, width, 2):
            off = row + x * channels
            r, g, b = pix[off], pix[off + 1], pix[off + 2]
            if g > min_g and g > r + dominance and g > b + dominance:
                count += 1
                if x < x_min:
                    x_min = x
                if x > x_max:
                    x_max = x
                if y < y_min:
                    y_min = y
                if y > y_max:
                    y_max = y
    if count == 0:
        return None
    return (x_min, y_min, x_max, y_max, count)
