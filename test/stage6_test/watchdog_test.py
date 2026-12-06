"""Watchdog test: Wi-Fi stays "connected" while transport fails.

Sets the test server to close TLS connections (transport error) and expects
main.cpp to force a Wi-Fi reconnect after WIFI_LINK_FAILURE_THRESHOLD
consecutive failures, then recover when the server responds again.
"""

import os
import sys
import time

import serial

BASE = os.path.dirname(os.path.abspath(__file__))
CODE_FILE = os.path.join(BASE, "server", "code.txt")
PORT = sys.argv[1] if len(sys.argv) > 1 else "COM3"

INTERESTING = ("[WIFI]", "[CHECK]", "[OK]", "[ALARM]", "[STATE]", "[TEST]")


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
    got_ok = False
    while time.time() - start < 60:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        if "[OK] HTTP 200 restored" in line:
            got_ok = True
            break
    if not got_ok:
        print("TEST: no initial connection", flush=True)
        ser.close()
        return 1

    print("TEST: server -> close (transport errors while Wi-Fi is up)", flush=True)
    set_code("close")

    forced = False
    error_count = 0
    deadline = time.time() + 60
    while time.time() < deadline and not forced:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if "network error" in line:
            error_count += 1
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        if "forcing reconnect" in line:
            forced = True

    if not forced:
        print("TEST: watchdog did not fire", flush=True)
        ser.close()
        return 1

    print("TEST: watchdog fired, restoring server 200", flush=True)
    set_code("200")

    recovered = False
    deadline = time.time() + 60
    while time.time() < deadline:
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
    print(f"TEST: transport errors before forced reconnect={error_count}", flush=True)
    if recovered:
        print("TEST: recovered after forced reconnect", flush=True)
        return 0
    print("TEST: no recovery after forced reconnect", flush=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
