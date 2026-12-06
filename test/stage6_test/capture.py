"""Reset the board on a serial port and print the boot log for a fixed time."""

import sys
import time

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM3"
DURATION = float(sys.argv[2]) if len(sys.argv) > 2 else 40.0

ser = serial.Serial(PORT, 115200, timeout=0.5)
ser.dtr = False
ser.rts = True
time.sleep(0.15)
ser.rts = False
time.sleep(0.1)
ser.reset_input_buffer()

start = time.time()
while time.time() - start < DURATION:
    raw = ser.readline()
    if raw:
        line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        print(f"{time.time() - start:6.1f}s {line}", flush=True)

ser.close()
print(f"CAPTURE: done after {time.time() - start:.1f}s", flush=True)
