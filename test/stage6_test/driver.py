"""Stage 6 scenario driver.

Drives test/stage6_test/server/code.txt while watching the ESP8266 serial log.

Steps:
  0. 200 -> expect initial OK
  1. 404 -> expect first warning
  2. four more 404s -> expect alarm (5/5)
  3. 200 -> expect alarm cleared
  4. 404 -> expect warning (1/5)
  5. close repeatedly -> expect alarm on the mixed 5th failure
  6. 404 -> expect "while active", no clear
  7. 200 -> expect clear, then force WiFi.disconnect()
  8. expect Idle -> WifiConnecting
  9. expect WifiConnecting -> Checking
 10. expect immediate CHECK start
"""

import os
import re
import sys
import time

import serial

BASE = os.path.dirname(os.path.abspath(__file__))
CODE_FILE = os.path.join(BASE, "server", "code.txt")
PORT = sys.argv[1] if len(sys.argv) > 1 else "COM3"
TOTAL_TIMEOUT = 240


def set_code(value):
    with open(CODE_FILE, "w", encoding="ascii") as handle:
        handle.write(value)
    print(f"HARNESS: code={value}", flush=True)


def main():
    ser = serial.Serial(PORT, 115200, timeout=0.7)
    ser.dtr = False
    ser.rts = True
    time.sleep(0.15)
    ser.rts = False
    time.sleep(0.1)
    ser.reset_input_buffer()

    set_code("200")
    step = 0
    start = time.time()
    deadline = start + TOTAL_TIMEOUT

    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if not line:
            continue
        print(f"{time.time() - start:6.1f}s {line}", flush=True)

        if step == 0 and "[OK] HTTP 200 restored" in line:
            step = 1
            set_code("404")
        elif step == 1 and "[WARN] HTTP 404" in line:
            step = 2
            print("HARNESS: first 404 warning seen", flush=True)
        elif step == 2 and "[ALARM] HTTP 404 (5/5)" in line:
            step = 3
            set_code("200")
        elif step == 3 and "[OK] HTTP 200 restored" in line:
            step = 4
            set_code("404")
        elif step == 4 and "[WARN] HTTP 404" in line:
            step = 5
            set_code("close")
        elif step == 5 and "(5/5) -> alert" in line:
            step = 6
            set_code("404")
        elif step == 6 and "HTTP 404 while active" in line:
            step = 7
            set_code("200")
        elif step == 7 and "[OK] HTTP 200 restored" in line:
            step = 8
            print("HARNESS: forcing WiFi.disconnect()", flush=True)
            ser.write(b"d")
        elif step == 8 and "[STATE] Idle -> WifiConnecting" in line:
            step = 9
            print("HARNESS: WiFi loss detected", flush=True)
        elif step == 9 and "[STATE] WifiConnecting -> Checking" in line:
            step = 10
            print("HARNESS: reconnected, check started immediately", flush=True)
        elif step == 10 and "[CHECK] start" in line:
            step = 11
            print("HARNESS: immediate check confirmed", flush=True)
            break

    ser.close()
    print(f"HARNESS: finished at step {step} after {time.time() - start:.1f}s", flush=True)
    return 0 if step == 11 else 1


if __name__ == "__main__":
    sys.exit(main())
