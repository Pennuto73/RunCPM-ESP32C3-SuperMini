#!/usr/bin/env python3
"""User GPIOs (userio_core.h, ports 1Ah-1Dh) through the posix RunCPM build.

usage: run_userio.py <RunCPM binary built with GPIO=1> <sd folder>

Runs GPIO.BAS in MBASIC with the simulated pins: the input level and the
analog reading come from RUNCPM_GPIO_IN / RUNCPM_GPIO_ADC, every change is
read back from RUNCPM_GPIO_LOG.
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run_session import Session, check  # noqa: E402


def main():
    binary, sd = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    log = os.path.join(tempfile.mkdtemp(), "gpio.log")
    os.environ["RUNCPM_GPIO_LOG"] = log
    os.environ["RUNCPM_GPIO_IN"] = "1"
    os.environ["RUNCPM_GPIO_ADC"] = "2048"
    s = Session(binary, sd)
    try:
        s.read_until("A0>")
        s.send("MBASIC GPIO\r")
        out = s.read_until("Ok", timeout=60)
        with open(log) as f:
            lines = [ln.strip() for ln in f if ln.strip()]
        check(lines[:10] == ["gpio 8 0", "gpio 8 1"] * 5, "GPIO.BAS: GPIO8 blinked 5 times")
        check("port 1Ah reads 3 )" in out, "port 1Ah: bit 1 = disk LED on, bit 0 = level high")
        check(lines[10:] == ["gpio 3 mode 1", "gpio 3 mode 5", "gpio 3 mode 4", "gpio 3 mode 0"],
              "GPIO.BAS: GPIO3 modes pull-up, millivolts, raw, input (%s)" % lines[10:])
        check("pull-up: level 1" in out and "analog: 1650 mV" in out and "analog: 2048 of 4095" in out,
              "GPIO3: level and analog readings (low byte + high byte)")
        s.send("SYSTEM\r")
        s.read_until("A0>")
        s.send("EXIT\r")
        s.wait_exit()
    except Exception as e:
        print(s.log.decode(errors="replace")[-3000:])
        print("FAIL", e)
        sys.exit(1)
    print("user GPIO session OK")


if __name__ == "__main__":
    main()
