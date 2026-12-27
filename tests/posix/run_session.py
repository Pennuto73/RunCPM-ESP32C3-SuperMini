#!/usr/bin/env python3
"""Drives the posix RunCPM build through a pseudo-terminal.

usage: run_session.py <RunCPM binary> <sd folder>

Boots RunCPM in <sd folder> (prepared with tools/prepare_sd.sh), waits for
the A> prompt, runs a few commands from the master disk and exits with EXIT.
Prints the session transcript and exits non-zero on the first failed check.
"""
import os
import pty
import re
import select
import sys
import time

TIMEOUT = 20.0


class Session:
    def __init__(self, binary, cwd):
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            os.chdir(cwd)
            os.execv(binary, [binary])
        self.buf = b""
        self.log = b""

    def read_until(self, token, timeout=TIMEOUT):
        token = token.encode()
        end = time.time() + timeout
        while token not in self.buf:
            left = end - time.time()
            if left <= 0:
                raise TimeoutError("timeout waiting for %r; got:\n%s" % (token, self.buf.decode(errors="replace")))
            r, _, _ = select.select([self.fd], [], [], left)
            if r:
                try:
                    data = os.read(self.fd, 4096)
                except OSError:
                    data = b""
                if not data:
                    raise EOFError("RunCPM exited; got:\n" + self.buf.decode(errors="replace"))
                self.buf += data
                self.log += data
        idx = self.buf.index(token) + len(token)
        before, self.buf = self.buf[:idx], self.buf[idx:]
        return before.decode(errors="replace")

    def send(self, text):
        for ch in text.encode():
            os.write(self.fd, bytes([ch]))
            time.sleep(0.005)

    def wait_exit(self, timeout=TIMEOUT):
        end = time.time() + timeout
        while time.time() < end:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                return status
            try:
                r, _, _ = select.select([self.fd], [], [], 0.1)
                if r:
                    self.log += os.read(self.fd, 4096)
            except OSError:
                pass
        raise TimeoutError("RunCPM did not exit")


def check(cond, what):
    print(("PASS " if cond else "FAIL ") + what)
    if not cond:
        sys.exit(1)


def main():
    binary, sd = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    s = Session(binary, sd)
    try:
        boot = s.read_until("A0>")
        check("RunCPM Version" in boot, "boot banner")
        check(True, "reached A> prompt (internal CCP shows A0>)")

        s.send("DIR *.COM\r")
        out = s.read_until("A0>")
        check("Z80ASM" in out and "EXIT" in out, "DIR lists master disk .COM files")

        # Run a .COM from the master disk: assemble CONSOLE7.Z80 with Z80ASM
        s.send("ERA CONSOLE7.COM\r")
        s.read_until("A0>")
        s.send("Z80ASM CONSOLE7/F\r")
        out = s.read_until("A0>", timeout=60)
        check("Z80ASM" in out, "Z80ASM.COM started")
        check(os.path.exists(os.path.join(sd, "A", "0", "CONSOLE7.COM")), "Z80ASM produced CONSOLE7.COM")

        # BENCH: assemble the source added by prepare_sd.sh and run it
        s.send("ERA BENCH.COM\r")
        s.read_until("A0>")
        s.send("Z80ASM BENCH/F\r")
        out = s.read_until("A0>", timeout=60)
        check(" 0 Error(s)" in out, "Z80ASM assembles BENCH.Z80")
        s.send("BENCH\r")
        out = s.read_until("A0>", timeout=60)
        check("CPU:" in out and "MHz" in out, "BENCH CPU result")
        check("Disk read:" in out and "KB/s" in out and "error" not in out, "BENCH disk results")
        check("read back correctly" in out, "BENCH reads back the records it wrote")
        check("Console:" in out and "bytes/s" in out, "BENCH console result")
        check(not os.path.exists(os.path.join(sd, "A", "0", "BENCH.$$$")), "BENCH deletes its test file")

        # Line editing: backspace (0x08) and DEL (0x7F) both erase a character
        s.send("DIX\x08R ASM.COM\r")
        out = s.read_until("A0>")
        check("ASM" in out and "COM" in out and "No file" not in out, "BS (0x08) edits the command line")
        s.send("DIX\x7fR ASM.COM\r")
        out = s.read_until("A0>")
        check("ASM" in out and "COM" in out and "No file" not in out, "DEL (0x7F) edits the command line")

        # History and VT100 keys at the prompt (LINE_HISTORY build)
        UP, DOWN, LEFT, HOME, DEL = "\x1b[A", "\x1b[B", "\x1b[D", "\x1b[H", "\x1b[3~"
        s.send("TYPE INFO.TXT\r")
        out = s.read_until("A0>")
        check("Main RunCPM disk" in out, "TYPE INFO.TXT")
        s.send("DIR LOAD.COM\r")
        s.read_until("A0>")
        s.send(UP + UP + "\r")
        out = s.read_until("A0>")
        check("Main RunCPM disk" in out, "up, up recalls the command before the last")
        s.send(UP + "\r")
        out = s.read_until("A0>")
        check("Main RunCPM disk" in out, "up recalls the last command (the recalled one is the newest)")
        s.send("DIR XS" + UP + UP + DOWN + DOWN + "UB.COM\r")
        out = s.read_until("A0>")
        check(re.search(r"XSUB +COM", out) and "No file" not in out, "down past the newest gives back the line being typed")
        s.send("DIR PX.COM" + LEFT * 5 + DEL + "IP\r")
        out = s.read_until("A0>")
        check(re.search(r"PIP +COM", out) and "No file" not in out, "left arrow and Delete edit the line")
        s.send("R ASM.COM" + HOME + "DI\r")
        out = s.read_until("A0>")
        check(re.search(r"ASM +COM", out) and "No file" not in out, "Home moves to the start of the line")
        s.send("\x1bDIR LOAD.COM\r")
        out = s.read_until("A0>")
        check(re.search(r"LOAD +COM", out) and "No file" not in out, "a lone ESC is dropped")
        s.send("\x1bOA\r")
        out = s.read_until("A0>")
        check(re.search(r"LOAD +COM", out), "ESC O A (application cursor keys) recalls too")
        s.send(UP * 5)
        time.sleep(0.5)
        r, _, _ = select.select([s.fd], [], [], 0.2)
        if r:
            s.buf += os.read(s.fd, 4096)
        check(b"\x07" not in s.buf, "5 commands kept: no bell for the first 5 ups")
        s.send(UP)
        out = s.read_until("\x07")
        check(True, "bell after the oldest of the 5 kept commands")
        s.send("\x15\r")
        s.read_until("A0>")

        # Ctrl-C at the prompt: warm boot back to the prompt
        s.send("\x03")
        s.read_until("A0>")
        check(True, "Ctrl-C at the prompt returns to A>")

        s.send("EXIT\r")
        status = s.wait_exit()
        check(os.WIFEXITED(status), "EXIT terminates RunCPM")
    finally:
        sys.stdout.write("\n----- transcript -----\n")
        sys.stdout.write(s.log.decode(errors="replace").replace("\r", ""))
        sys.stdout.write("\n----------------------\n")


if __name__ == "__main__":
    main()
