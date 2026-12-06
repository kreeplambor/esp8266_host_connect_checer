"""Long Wi-Fi outage test.

Connects normally, then switches the runtime SSID to an unreachable one for
5.5 minutes (simulating a lost AP), watches reconnect attempts, restores the
SSID and measures recovery time.
"""

import os
import sys
import time

import serial

BASE = os.path.dirname(os.path.abspath(__file__))
CODE_FILE = os.path.join(BASE, "server", "code.txt")
PORT = sys.argv[1] if len(sys.argv) > 1 else "COM3"
OUTAGE_SEC = float(sys.argv[2]) if len(sys.argv) > 2 else 330.0
RECOVERY_WAIT_SEC = 100.0

INTERESTING = ("[WIFI]", "[CHECK]", "[OK]", "[ALARM]", "[STATE]", "[TEST]")
BEGIN_MARK = "[WIFI] begin attempt"


def set_code(value):
    with open(CODE_FILE, "w", encoding="ascii") as handle:
        handle.write(value)


def main():
    set_code("200")
    ser = serial.Serial(PORT, 115200, timeout=0.7)
    ser.dtr = False
    ser.rts = True
    time.sleep(0.15)
    ser.rts = False
    time.sleep(0.1)
    ser.reset_input_buffer()

    start = time.time()
    boot_deadline = start + 60
    connected = False
    while time.time() < boot_deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        if "[OK] HTTP 200 restored" in line:
            connected = True
            break
    if not connected:
        print("TEST: no initial connection", flush=True)
        ser.close()
        return 1

    print("TEST: initial connection OK, forcing bad SSID", flush=True)
    ser.write(b"x")
    outage_start = time.time()
    begin_times = []
    last_line = ""

    while time.time() - outage_start < OUTAGE_SEC:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if BEGIN_MARK in line:
            begin_times.append(time.time() - outage_start)
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        last_line = line

    print(f"TEST: outage done, attempts={len(begin_times)} times={['%.1f' % t for t in begin_times]}",
          flush=True)
    gap = [begin_times[i] - begin_times[i - 1] for i in range(1, len(begin_times))]
    print(f"TEST: attempt gaps={['%.1f' % g for g in gap]}", flush=True)

    print("TEST: restoring SSID, waiting for scheduled retry", flush=True)
    ser.write(b"y")
    restore_start = time.time()
    recovered = False
    while time.time() - restore_start < RECOVERY_WAIT_SEC:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        if "[OK] HTTP 200 restored" in line:
            recovered = True
            break

    ser.close()
    if recovered:
        print(f"TEST: recovered {time.time() - restore_start:.1f}s after SSID restore", flush=True)
        return 0
    print("TEST: recovery timeout", flush=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
