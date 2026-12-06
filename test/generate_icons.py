"""Generate placeholder 64x48 status icons into ``bitmaps/*.h``.

The generated headers are included by ``src/display_manager.cpp``. Design
mockups in ``bitmaps/*.vc`` and ``bitmaps/*.txt`` are local-only and are not
touched by this script.
"""

from pathlib import Path

W, H = 64, 48
ROOT = Path(__file__).resolve().parent.parent
BITMAPS = ROOT / "bitmaps"


def blank():
    return [[0] * W for _ in range(H)]


def draw_line(grid, x0, y0, x1, y1, thickness=3):
    dx = abs(x1 - x0)
    sx = 1 if x0 < x1 else -1
    dy = -abs(y1 - y0)
    sy = 1 if y0 < y1 else -1
    err = dx + dy
    x, y = x0, y0
    radius = thickness // 2
    while True:
        for oy in range(-radius, radius + 1):
            for ox in range(-radius, radius + 1):
                px, py = x + ox, y + oy
                if 0 <= px < W and 0 <= py < H:
                    grid[py][px] = 1
        if x == x1 and y == y1:
            break
        e2 = 2 * err
        if e2 >= dy:
            err += dy
            x += sx
        if e2 <= dx:
            err += dx
            y += sy


def to_vertical_bytes(grid):
    data = []
    for page in range(H // 8):
        for x in range(W):
            value = 0
            for bit in range(8):
                if grid[page * 8 + bit][x]:
                    value |= 1 << bit
            data.append(value)
    return data


def format_array(name, data):
    lines = [f"const uint8_t {name}[] PROGMEM = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02X}" for b in data[i:i + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def write_header(path, name, data, comment):
    path.write_text(
        "#pragma once\n\n"
        "#include <Arduino.h>\n\n"
        f"// {comment}\n"
        f"{format_array(name, data)}\n",
        encoding="utf-8",
        newline="\n",
    )
    print(f"Updated {path}")


status = blank()
# V shape placeholder scaled to 64x48: right arm top-right -> bottom-center,
# left arm mid-left -> bottom-center.
draw_line(status, 48, 7, 16, 47, 3)
draw_line(status, 0, 27, 16, 47, 3)
status_data = to_vertical_bytes(status)

alarm = blank()
# X shape placeholder scaled to 64x48.
draw_line(alarm, 8, 7, 56, 47, 3)
draw_line(alarm, 56, 7, 8, 47, 3)
alarm_data = to_vertical_bytes(alarm)

BITMAPS.mkdir(exist_ok=True)
write_header(
    BITMAPS / "status-ok.h",
    "statusIcon64x48",
    status_data,
    "«Галочка»: хост доступен, аварии нет.",
)
write_header(
    BITMAPS / "status-alarm.h",
    "alarmIcon64x48",
    alarm_data,
    "«Крестик»: сервис недоступен, активная авария.",
)

print(f"statusIcon64x48: {len(status_data)} bytes")
print(f"alarmIcon64x48: {len(alarm_data)} bytes")
