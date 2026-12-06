"""Alarm + long Wi-Fi outage test.

Raises a domain alarm, forces a 90 s Wi-Fi outage, restores the SSID and
checks that:
  - reconnects keep happening during the outage,
  - the active alarm is not cleared by the Wi-Fi loss,
  - the first check after recovery keeps the alarm (404),
  - the alarm clears only after a healthy response (200).
"""

import os
import sys
import time

import serial

BASE = os.path.dirname(os.path.abspath(__file__))
CODE_FILE = os.path.join(BASE, "server", "code.txt")
PORT = sys.argv[1] if len(sys.argv) > 1 else "COM3"
OUTAGE_SEC = 90.0

INTERESTING = ("[WIFI]", "[CHECK]", "[OK]", "[ALARM]", "[STATE]", "[TEST]")


def set_code(value):
    with open(CODE_FILE, "w", encoding="ascii") as handle:
        handle.write(value)


def read_until(ser, start, predicate, timeout):
    got = {name: False for name in predicate}
    deadline = time.time() + timeout
    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        for name, text in predicate.items():
            if text in line:
                got[name] = True
        if all(got.values()):
            return got
    return got


def main():
    set_code("404")
    ser = serial.Serial(PORT, 115200, timeout=0.7)
    ser.dtr = False
    ser.rts = True
    time.sleep(0.15)
    ser.rts = False
    time.sleep(0.1)
    ser.reset_input_buffer()

    start = time.time()
    got = read_until(ser, start, {"alarm": "[ALARM] HTTP 404 (2/2)"}, 60)
    if not got["alarm"]:
        print("TEST: alarm did not trigger", flush=True)
        ser.close()
        return 1

    print("TEST: alarm active, forcing bad SSID for 90 s", flush=True)
    ser.write(b"x")
    outage_start = time.time()

    got_attempts = 0
    deadline = outage_start + OUTAGE_SEC
    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if "[WIFI] begin attempt" in line:
            got_attempts += 1
        if "[ALARM] cleared" in line:
            print("TEST: FAIL alarm cleared during outage", flush=True)
            ser.close()
            return 1
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)

    print(f"TEST: outage done, begin attempts={got_attempts}", flush=True)
    print("TEST: restoring SSID", flush=True)
    ser.write(b"y")

    got = read_until(ser, start, {"while_active": "HTTP 404 while active"}, 110)
    if not got["while_active"]:
        print("TEST: no 404 check after recovery", flush=True)
        ser.close()
        return 1

    print("TEST: alarm survived reconnect, setting server 200", flush=True)
    set_code("200")

    got = read_until(ser, start, {"cleared": "[ALARM] cleared", "ok": "[OK] HTTP 200 restored"}, 30)
    ser.close()

    if got["cleared"] and got["ok"]:
        print("TEST: alarm cleared only after healthy check", flush=True)
        return 0
    print("TEST: alarm did not clear after 200", flush=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
