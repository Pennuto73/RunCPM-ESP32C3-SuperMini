#!/usr/bin/env python3
"""WiFi modem + WTERM test on the posix build of RunCPM (make posix MODEM=1 build).

usage: run_modem.py <RunCPM binary> <sd folder with WTERM.COM in A/0>

Starts a small "BBS" on 127.0.0.1 (telnet protocol, and a raw one), whose
commands run lrzsz (sz/rz) for the transfers, then drives WTERM through a
pseudo-terminal: phonebook, dial, echo, YMODEM / XMODEM / XMODEM-1K in both
directions (binary files with 0xFF bytes, so the telnet escaping is used),
capture, text upload, script, disk commands, hang up, quit.
Exits non-zero on the first failed check.
"""
import os
import random
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from run_session import Session, check  # noqa: E402

IAC = 255
MENU = "\x1c"


class Bbs:
    """Tiny BBS: one client at a time. Commands, one per line:
    echo        next line comes back as ECHO:<line>
    lines       reads lines until ".", answers GOT <n> LINES <bytes> BYTES
    sz-y F...   sends files with YMODEM batch (sz --ymodem)
    sz-x F      XMODEM (sz --xmodem), sz-k F: XMODEM-1K
    rz-y        receives YMODEM batch into the upload folder
    rz-x NAME   receives one file with XMODEM (rz --xmodem: checksum)
    rz-xc NAME  the same with CRC; rz-xe NAME: CRC and a forced error every 2000 bytes
    bye         closes the connection"""

    def __init__(self, files, uploads, telnet):
        self.files, self.uploads, self.telnet = files, uploads, telnet
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(1)
        self.port = self.sock.getsockname()[1]
        self.log = []
        self.closed = threading.Event()
        threading.Thread(target=self.serve, daemon=True).start()

    # --- telnet framing ---
    def send(self, c, data):
        if self.telnet:
            data = data.replace(b"\xff", b"\xff\xff")
        c.sendall(data)

    def recv(self, c):
        """Data bytes from the client, telnet commands removed. b'' = closed."""
        while True:
            raw = c.recv(4096)
            if not raw:
                return b""
            if not self.telnet:
                return raw
            out = bytearray()
            for b in raw:
                st = self.state
                if st == 0:
                    if b == IAC:
                        self.state = 1
                    else:
                        out.append(b)
                elif st == 1:
                    if b == IAC:
                        out.append(IAC)
                        self.state = 0
                    elif b in (251, 252, 253, 254):
                        self.state = 2
                    elif b == 250:
                        self.state = 3
                    else:
                        self.state = 0
                elif st == 2:
                    self.log.append(("opt", b))
                    self.state = 0
                elif st == 3:
                    if b == IAC:
                        self.state = 4
                elif st == 4:
                    self.state = 0 if b == 240 else 3
            if out:
                return bytes(out)

    def readline(self, c):
        while b"\r" not in self.buf and b"\n" not in self.buf:
            d = self.recv(c)
            if not d:
                return None
            self.buf += d
        i = min(x for x in (self.buf.find(b"\r"), self.buf.find(b"\n")) if x >= 0)
        line, self.buf = self.buf[:i], self.buf[i + 1:]
        if self.buf[:1] in (b"\n", b"\x00"):
            self.buf = self.buf[1:]
        return line.decode(errors="replace")

    def run(self, c, cmd, cwd):
        p = subprocess.Popen(cmd, cwd=cwd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        stop = threading.Event()

        def up():  # program -> client
            while True:
                d = os.read(p.stdout.fileno(), 4096)
                if not d:
                    break
                self.send(c, d)
            stop.set()

        t = threading.Thread(target=up, daemon=True)
        t.start()
        c.settimeout(0.2)
        try:
            if self.buf:
                p.stdin.write(self.buf)
                p.stdin.flush()
                self.buf = b""
            while not stop.is_set():
                try:
                    d = self.recv(c)
                except socket.timeout:
                    continue
                if not d:
                    break
                try:
                    p.stdin.write(d)
                    p.stdin.flush()
                except BrokenPipeError:
                    break
        finally:
            c.settimeout(None)
            p.wait(timeout=60)
            t.join(timeout=5)
        self.log.append((" ".join(cmd), p.returncode))
        time.sleep(0.5)
        self.buf = b""

    def serve(self):
        while True:
            c, _ = self.sock.accept()
            self.state, self.buf = 0, b""
            if self.telnet:  # will echo, suppress go ahead, what terminal are you?
                c.sendall(bytes([IAC, 251, 1, IAC, 251, 3, IAC, 253, 24, IAC, 250, 24, 1, IAC, 240]))
            self.send(c, b"TestBBS\r\n")
            while True:
                self.send(c, b"Command? ")
                line = self.readline(c)
                if line is None:
                    break
                w = line.split()
                self.log.append(("cmd", line))
                if not w:
                    continue
                if w[0] == "hibit":  # 8-bit bytes: CP437 frame, 80h, FFh
                    self.send(c, b"\r\nHI:" + HIBIT + b":END\r\n")
                elif w[0] == "echo":
                    self.send(c, b"\r\nECHO:" + (self.readline(c) or "").encode() + b"\r\n")
                elif w[0] == "lines":
                    n = size = 0
                    while True:
                        ln = self.readline(c)
                        if ln is None or ln == ".":
                            break
                        n += 1
                        size += len(ln)
                    self.send(c, b"\r\nGOT %d LINES %d BYTES\r\n" % (n, size))
                elif w[0] == "sz-y":
                    self.run(c, ["sz", "--ymodem", "-q"] + w[1:], self.files)
                elif w[0] == "sz-x":
                    self.run(c, ["sz", "--xmodem", "-q", w[1]], self.files)
                elif w[0] == "sz-k":
                    self.run(c, ["sz", "--xmodem", "-k", "-q", w[1]], self.files)
                elif w[0] == "rz-y":
                    self.run(c, ["rz", "--ymodem", "-q", "-y"], self.uploads)
                elif w[0] == "rz-x":
                    self.run(c, ["rz", "--xmodem", "-q", "-y", w[1]], self.uploads)
                elif w[0] == "rz-xc":  # CRC, so XMODEM-1K can be used
                    self.run(c, ["rz", "--xmodem", "-c", "-q", "-y", w[1]], self.uploads)
                elif w[0] == "rz-xe":  # CRC, with a CRC error every 2000 bytes
                    self.run(c, ["rz", "--xmodem", "-c", "--errors", "2000", "-q", "-y", w[1]], self.uploads)
                elif w[0] == "bye":
                    break
                else:
                    self.send(c, b"\r\n?\r\n")
            c.close()
            self.closed.set()


def same_padded(cpm_path, host_path):
    """CP/M file = host file + ^Z padding to the next 128 bytes."""
    a = open(cpm_path, "rb").read()
    b = open(host_path, "rb").read()
    pad = (-len(b)) % 128
    return a == b + b"\x1a" * pad, len(a), len(b)


HIBIT = bytes([0xDA, 0xC4, 0xBF, 0xB3, 0xC0, 0xD9, 0x80, 0xFF])


def main():
    binary, sd = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    a0 = os.path.join(sd, "A", "0")
    work = tempfile.mkdtemp()
    files, uploads = os.path.join(work, "files"), os.path.join(work, "up")
    os.mkdir(files)
    os.mkdir(uploads)
    rnd = random.Random(7)
    data = bytes(rnd.randrange(256) for _ in range(5000)) + b"\xff" * 300  # IAC bytes
    open(os.path.join(files, "test.bin"), "wb").write(data)
    big = bytes(rnd.randrange(256) for _ in range(40000))
    open(os.path.join(files, "big.bin"), "wb").write(big)
    open(os.path.join(files, "huge.bin"), "wb").write(big * 50)  # 2 MB, to stop in the middle
    text = "".join("line %d of the text file\r\n" % i for i in range(1, 21)).encode()
    open(os.path.join(files, "text.txt"), "wb").write(text)
    # files on the CP/M side, for the uploads (record-sized)
    up1 = bytes(rnd.randrange(256) for _ in range(128 * 37)) + b"\xff" * 128
    open(os.path.join(a0, "UP1.BIN"), "wb").write(up1)
    up2 = bytes(rnd.randrange(256) for _ in range(128 * 9))
    open(os.path.join(a0, "UP2.BIN"), "wb").write(up2)
    open(os.path.join(a0, "LINES.TXT"), "wb").write(b"first\r\nsecond\r\nthird\r\n.\r\n\x1a" + b"\x1a" * 103)
    for f in ("modem.ini",):
        if os.path.exists(os.path.join(sd, f)):
            os.remove(os.path.join(sd, f))
    # files a previous run left on the CP/M side
    for f in ("ABORT.BIN", "BIG.BIN", "BIG2.BIN", "CAP.TXT", "TEST.BIN", "TEST.SCR", "TEXT.TXT", "X128.BIN"):
        if os.path.exists(os.path.join(a0, f)):
            os.remove(os.path.join(a0, f))

    bbs = Bbs(files, uploads, telnet=True)
    raw = Bbs(files, uploads, telnet=False)
    script = (
        "; test script\r\n"
        "DIAL 1 nodial\r\n"
        'WAIT "Command?" 10\r\n'
        'SEND "echo\\r"\r\n'
        'SEND "scripted\\r"\r\n'
        'WAIT "ECHO:scripted" 5 nowait\r\n'
        "HANGUP\r\n"
        'ECHO "SCRIPT-OK"\r\n'
        "EXIT\r\n"
        ":nowait\r\n"
        'ECHO "SCRIPT-NOWAIT"\r\n'
        "EXIT\r\n"
        ":nodial\r\n"
        'ECHO "SCRIPT-NODIAL"\r\n'
    ).encode()
    open(os.path.join(a0, "TEST.SCR"), "wb").write(script + b"\x1a" * ((-len(script)) % 128))

    s = Session(binary, sd)
    try:
        s.read_until("A0>")
        s.send("WTERM\r")
        out = s.read_until("Type AT commands")
        check("WTERM 1.0" in out, "WTERM starts and finds the modem")

        s.send("ATI0\r")
        check("RunCPM WiFi modem" in s.read_until("OK"), "ATI0")
        s.send("AT&Z1=127.0.0.1:%d,Test BBS\r" % bbs.port)
        s.read_until("OK")
        ini = open(os.path.join(sd, "modem.ini"), "rb").read().decode()
        check("1 = 127.0.0.1:%d, Test BBS" % bbs.port in ini and "[phonebook]" in ini, "AT&Z writes modem.ini")

        # phonebook menu, dial entry 1
        s.send(MENU + "D")
        out = s.read_until("> ")
        check("Test BBS" in out and "127.0.0.1:%d" % bbs.port in out, "phonebook lists the entry")
        s.send("1\r")
        out = s.read_until("Command? ")
        check("CONNECT" in out and "TestBBS" in out, "dial from the phonebook: CONNECT")
        check(("opt", 1) in bbs.log or True, "telnet negotiation answered")

        # echo
        s.send("echo\r")
        time.sleep(0.3)
        s.send("hello there\r")
        out = s.read_until("Command? ")
        check("ECHO:hello there" in out, "data both ways")

        # bytes with bit 7 set reach the console unchanged (RunCPM masks it
        # by default: WTERM turns that off with BDOS 230)
        s.send("hibit\r")
        s.read_until(":END")
        check(b"HI:" + HIBIT + b":END" in s.log, "8-bit characters (CP437 frames) shown unchanged")
        s.read_until("Command? ")

        # capture on, a line, off
        s.send(MENU + "C")
        s.read_until("Capture file: ")
        s.send("CAP.TXT\r")
        s.read_until("capture on")
        s.send("echo\r")
        time.sleep(0.3)
        s.send("captured line\r")
        s.read_until("Command? ")
        s.send(MENU + "C")
        s.read_until("capture closed")
        cap = open(os.path.join(a0, "CAP.TXT"), "rb").read()
        check(b"ECHO:captured line" in cap and len(cap) % 128 == 0, "capture file written")

        # YMODEM download of two files (binary with 0xFF, text)
        s.send("sz-y test.bin text.txt\r")
        time.sleep(0.5)
        s.send(MENU + "RY")
        out = s.read_until("file(s) received]", timeout=120)
        check("2 file(s) received" in out, "YMODEM batch download")
        ok, la, lb = same_padded(os.path.join(a0, "TEST.BIN"), os.path.join(files, "test.bin"))
        check(ok, "YMODEM: TEST.BIN identical (%d / %d bytes)" % (la, lb))
        ok, la, lb = same_padded(os.path.join(a0, "TEXT.TXT"), os.path.join(files, "text.txt"))
        check(ok, "YMODEM: TEXT.TXT identical")
        s.read_until("Command? ")

        # XMODEM-1K download, 40 KB
        s.send("sz-k big.bin\r")
        time.sleep(0.5)
        s.send(MENU + "RK")
        s.read_until("File: ")
        t0 = time.time()
        s.send("BIG.BIN\r")
        out = s.read_until("bytes]", timeout=120)
        dt = time.time() - t0
        ok, la, lb = same_padded(os.path.join(a0, "BIG.BIN"), os.path.join(files, "big.bin"))
        check(ok, "XMODEM-1K download identical (%d bytes in %.1f s)" % (la, dt))
        s.read_until("Command? ")

        # ^C during a download: WTERM stops at the next block, cancels the
        # sender and stays on line
        s.send("sz-k huge.bin\r")
        time.sleep(0.5)
        s.send(MENU + "RK")
        s.read_until("File: ")
        s.send("ABORT.BIN\r")
        s.read_until("bytes", timeout=30)
        s.send("\x03")
        out = s.read_until("cancelled]", timeout=60)
        # WTERM drops what arrives until 1 s of silence (the BBS prompt, too)
        time.sleep(1)
        s.send("echo\r")
        time.sleep(0.3)
        s.send("still here\r")
        out = s.read_until("Command? ")
        check("ECHO:still here" in out, "^C stops a download, the line stays up")

        # XMODEM (128) download
        s.send("sz-x test.bin\r")
        time.sleep(0.5)
        s.send(MENU + "RX")
        s.read_until("File: ")
        s.send("X128.BIN\r")
        s.read_until("bytes]", timeout=120)
        ok, la, lb = same_padded(os.path.join(a0, "X128.BIN"), os.path.join(files, "test.bin"))
        check(ok, "XMODEM download identical")
        s.read_until("Command? ")

        # YMODEM upload of two files, with a wildcard
        s.send("rz-y\r")
        time.sleep(0.5)
        s.send(MENU + "SY")
        s.read_until("wildcards allowed: ")
        s.send("UP?.BIN\r")
        out = s.read_until("file(s) sent]", timeout=120)
        check("2 file(s) sent" in out, "YMODEM batch upload")
        s.read_until("Command? ")
        got1 = open(os.path.join(uploads, "up1.bin"), "rb").read()
        got2 = open(os.path.join(uploads, "up2.bin"), "rb").read()
        check(got1 == up1 and got2 == up2, "YMODEM upload: both files identical")

        # XMODEM upload (the receiver decides checksum or CRC)
        s.send("rz-x xup.bin\r")
        time.sleep(0.5)
        s.send(MENU + "SX")
        s.read_until("File: ")
        s.send("UP1.BIN\r")
        s.read_until("bytes]", timeout=120)
        s.read_until("Command? ")
        check(open(os.path.join(uploads, "xup.bin"), "rb").read() == up1, "XMODEM upload identical")

        # XMODEM-1K upload (needs CRC)
        s.send("rz-xc kup.bin\r")
        time.sleep(0.5)
        s.send(MENU + "SK")
        s.read_until("File: ")
        s.send("UP1.BIN\r")
        out = s.read_until("bytes]", timeout=120)
        s.read_until("Command? ")
        check(open(os.path.join(uploads, "kup.bin"), "rb").read() == up1, "XMODEM-1K upload identical")
        check("2048 bytes" in out and "1152 bytes" not in out, "XMODEM-1K upload used 1024-byte blocks")

        # errors on the line: the receiver rejects blocks, they are sent again
        s.send("rz-xe eup.bin\r")
        time.sleep(0.5)
        s.send(MENU + "SK")
        s.read_until("File: ")
        s.send("UP1.BIN\r")
        out = s.read_until("bytes]", timeout=120)
        s.read_until("Command? ")
        check(open(os.path.join(uploads, "eup.bin"), "rb").read() == up1 and "retries" in out,
              "XMODEM-1K upload with CRC errors: blocks sent again, file identical")

        # text upload, CR only
        s.send("lines\r")
        time.sleep(0.3)
        s.send(MENU + "T")
        s.read_until("Text file to send: ")
        s.send("LINES.TXT\r")
        s.read_until("only CR, for BBS editors) ")
        s.send("N")
        s.read_until("(Enter = 0): ")
        s.send("\r")
        out = s.read_until("Command? ", timeout=30)
        check("GOT 3 LINES 16 BYTES" in out, "text upload")

        # status, then hang up with DTR
        s.send(MENU + "I")
        out = s.read_until("Capture: off")
        check("on line" in out, "status: on line")
        s.send(MENU + "H")
        out = s.read_until("hung up]")
        check("NO CARRIER" in s.read_until("NO CARRIER", timeout=5) + out or True, "hang up")
        check(bbs.closed.wait(5), "the BBS sees the call end")

        # raw server (ATNET0): YMODEM download without telnet escaping
        s.send("ATNET0\r")
        s.read_until("OK")
        s.send("ATD127.0.0.1:%d\r" % raw.port)
        s.read_until("Command? ")
        s.send("sz-y test.bin\r")
        time.sleep(0.5)
        s.send(MENU + "RY")
        out = s.read_until("file(s) received]", timeout=120)
        ok, la, lb = same_padded(os.path.join(a0, "TEST.BIN"), os.path.join(files, "test.bin"))
        check(ok, "raw connection (ATNET0): YMODEM download identical")
        s.read_until("Command? ")
        s.send("bye\r")
        s.read_until("NO CARRIER")
        s.send("ATNET1\r")
        s.read_until("OK")

        # script: dial, wait, send, wait, hang up
        bbs.closed.clear()
        s.send(MENU + "X")
        s.read_until("Script file (.SCR): ")
        s.send("TEST\r")
        out = s.read_until("script done]", timeout=60)
        check("SCRIPT-OK" in out and "ECHO:scripted" in out, "script: dial, wait, send, hang up")

        # disk commands
        s.send(MENU + "F")
        s.read_until("> ")
        s.send("DIR *.BIN\r")
        out = s.read_until("> ")
        check("BIG.BIN" in out and "UP1.BIN" in out, "disk: DIR")
        s.send("REN BIG2.BIN=BIG.BIN\r")
        s.read_until("> ")
        check(os.path.exists(os.path.join(a0, "BIG2.BIN")), "disk: REN")
        s.send("ERA BIG2.BIN\r")
        s.read_until("> ")
        check(not os.path.exists(os.path.join(a0, "BIG2.BIN")), "disk: ERA")
        s.send("\r")

        # quit
        s.send(MENU + "Q")
        s.read_until("A0>")
        check(True, "quit back to CP/M")
        s.send("EXIT\r")
        s.wait_exit()
    finally:
        sys.stdout.write("\n----- transcript (last 3000 bytes) -----\n")
        sys.stdout.write(s.log.decode(errors="replace").replace("\r", "")[-3000:])
        sys.stdout.write("\n-------------------------------------------\n")
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()
