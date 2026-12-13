#!/usr/bin/env python3
"""Capture the node's console output for a limited time, without a terminal.

Usage: serial_log.py [-p /dev/ttyACM0] [-t SECONDS] [--reset] [--until TEXT]

DTR and RTS are forced low before the port opens; otherwise opening the
USB-Serial/JTAG port can reset the chip into its bootloader. --reset pulses RTS
for a normal restart, so the boot log is captured from the first line. The port
is reopened if the chip drops off USB during a reset.
"""
import argparse
import sys
import time

import serial


def open_port(port):
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 0.1
    s.dtr = False
    s.rts = False
    s.open()
    return s


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-p", "--port", default="/dev/ttyACM0")
    ap.add_argument("-t", "--time", type=float, default=10.0, help="seconds to capture")
    ap.add_argument("--reset", action="store_true", help="restart the chip first")
    ap.add_argument("--until", help="stop as soon as this text was seen")
    a = ap.parse_args()

    end = time.time() + a.time
    s = None
    seen = ""
    reset_pending = a.reset
    while time.time() < end:
        try:
            if s is None:
                s = open_port(a.port)
                if reset_pending:
                    reset_pending = False
                    s.rts = True            # EN low, DTR stays low: normal boot
                    time.sleep(0.1)
                    s.rts = False
            data = s.read(4096)
        except (serial.SerialException, OSError):
            if s is not None:
                try:
                    s.close()
                except Exception:
                    pass
            s = None
            time.sleep(0.2)
            continue
        if data:
            text = data.decode("utf-8", errors="replace")
            sys.stdout.write(text)
            sys.stdout.flush()
            if a.until:
                seen = (seen + text)[-4096:]
                if a.until in seen:
                    break
    if s is not None:
        s.close()


if __name__ == "__main__":
    main()
