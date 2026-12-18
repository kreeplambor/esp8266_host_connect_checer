"""Status-store persistence test.

Verifies that the alarm flag and the status duration survive a reset:
  1. erase EEPROM and reset -> firmware seeds a fresh record;
  2. five 404s -> alarm, force commit, reset -> alarm restored, duration kept;
  3. 200 -> alarm cleared, force commit, reset -> "no alarm" restored.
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

INTERESTING = ("[STORE]", "[TEST]", "[ALARM]", "[OK]", "[WARN]", "[CHECK]", "[UI]")


def set_code(value):
    with open(CODE_FILE, "w", encoding="ascii") as handle:
        handle.write(value)
    print(f"HARNESS: code={value}", flush=True)


def reset_board(ser):
    ser.dtr = False
    ser.rts = True
    time.sleep(0.15)
    ser.rts = False
    time.sleep(0.1)
    ser.reset_input_buffer()


def read_line(ser):
    raw = ser.readline()
    if not raw:
        return ""
    return raw.decode("utf-8", errors="replace").rstrip("\r\n")


def wait_for(ser, predicate, timeout, start, label):
    deadline = time.time() + timeout
    while time.time() < deadline:
        line = read_line(ser)
        if not line:
            continue
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        if predicate(line):
            return line
    print(f"HARNESS: timeout waiting for {label}", flush=True)
    return ""


def last_duration(ser, seconds, start):
    """Read [UI] lines for a while and return the largest dur= value."""
    duration = None
    deadline = time.time() + seconds
    while time.time() < deadline:
        line = read_line(ser)
        if not line:
            continue
        if any(tag in line for tag in INTERESTING):
            print(f"{time.time() - start:6.1f}s {line}", flush=True)
        match = re.search(r"dur=(\d+)", line)
        if match:
            value = int(match.group(1))
            duration = value if duration is None else max(duration, value)
    return duration


def main():
    set_code("200")
    ser = serial.Serial()
    ser.port = PORT
    ser.baudrate = 115200
    ser.timeout = 0.7
    ser.dtr = False
    ser.rts = False
    ser.open()

    start = time.time()

    # Clean start: erase the store and restart from the same serial session.
    reset_board(ser)
    wait_for(ser, lambda s: "[BOOT]" in s, 20, start, "boot")
    ser.write(b"r")

    seeded = wait_for(ser, lambda s: "[STORE] seeded" in s, 40, start, "seeded record")
    if not seeded:
        ser.close()
        return 1
    if not wait_for(ser, lambda s: "[OK] HTTP 200 restored" in s, 60, start, "initial 200"):
        ser.close()
        return 1

    # Alarm: five consecutive 404 responses.
    print("HARNESS: server -> 404 (alarm expected)", flush=True)
    set_code("404")
    if not wait_for(ser, lambda s: "[ALARM] HTTP 404 (5/5) -> alert" in s, 90, start, "alarm"):
        ser.close()
        return 1

    ser.write(b"p")
    if not wait_for(ser, lambda s: "[TEST] store flushed" in s, 10, start, "flush 1"):
        ser.close()
        return 1
    before = last_duration(ser, 6, start)

    # Reset while the alarm is active and the server still returns 404.
    print("HARNESS: reset with active alarm", flush=True)
    reset_board(ser)
    restored_alarm = wait_for(ser, lambda s: "[STORE] restored alarm=1" in s, 30, start, "restored alarm")
    if not restored_alarm:
        ser.close()
        return 1
    wait_for(ser, lambda s: "[ALARM] HTTP 404 while active" in s, 90, start, "alarm after reboot")
    # После перезагрузки [UI] может появиться только после NTP-синка или
    # таймаута фоновой загрузки (60 с), поэтому окно чтения длиннее.
    after = last_duration(ser, 75, start)
    if after is None:
        print("HARNESS: no duration after reboot", flush=True)
        ser.close()
        return 1
    print(f"HARNESS: duration before reset={before}, after reset={after}", flush=True)
    if before is not None and after + 1000 < before:
        print("HARNESS: duration went backwards", flush=True)
        ser.close()
        return 1

    # Recovery: 200 clears the alarm.
    print("HARNESS: server -> 200 (alarm cleared)", flush=True)
    set_code("200")
    wait_for(ser, lambda s: "[ALARM] cleared" in s, 90, start, "alarm cleared")
    ser.write(b"p")
    wait_for(ser, lambda s: "[TEST] store flushed" in s, 10, start, "flush 2")

    # Reset again: no alarm must be restored.
    print("HARNESS: reset with no alarm", flush=True)
    reset_board(ser)
    if not wait_for(ser, lambda s: "[STORE] restored alarm=0" in s, 30, start, "restored no alarm"):
        ser.close()
        return 1
    if not wait_for(ser, lambda s: "[OK] HTTP 200 restored" in s, 90, start, "200 after reboot"):
        ser.close()
        return 1
    final = last_duration(ser, 8, start)

    # Leave a clean, alarm-free record. Production restores it unless its
    # configured start date differs, in which case the store is reseeded.
    ser.write(b"r")
    wait_for(ser, lambda s: "[STORE] seeded" in s, 40, start, "clean store")
    ser.close()

    print(f"HARNESS: final duration={final}", flush=True)
    print("HARNESS: persistence test passed", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
