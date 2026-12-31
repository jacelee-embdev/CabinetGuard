"""CM7 SOIP v2.0 acceptance. Only --write permits inactive-slot erase."""
import argparse
import binascii
import socket
import struct
import time
import zlib
from pathlib import Path

BASE = (0x08020000, 0x080A0000)
CAPACITY = 384 * 1024
CHUNK = 512
INFO, BEGIN, ERASE, START, DATA, END, VERIFY = range(2, 9)
OK, BAD_IMAGE, BUSY, PARAM, SESSION = 0, 5, 7, 8, 9


def check(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def log(*args):
    print(time.strftime("%H:%M:%S"), *args, flush=True)


def words(*values):
    return struct.pack("<" + "I" * len(values), *values)


def read_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        part = sock.recv(size - len(data))
        if not part:
            raise ConnectionError("peer disconnected")
        data.extend(part)
    return data


class Board:
    def __init__(self, server, peer):
        self.server = server
        self.peer = peer
        self.seq = 0

    def connect(self):
        conn, remote = self.server.accept()
        if remote[0] != self.peer:
            conn.close()
            raise RuntimeError(f"unexpected board {remote}")
        log("connected", remote)
        conn.settimeout(12)
        return conn

    def request(self, conn, cmd, payload, expected=OK):
        self.seq += 1
        body = struct.pack("<BBHH", 2, cmd, self.seq, len(payload)) + payload
        crc = binascii.crc_hqx(body, 0xFFFF)
        conn.sendall(b"\xaa\x55" + body + struct.pack("<H", crc))
        header = read_exact(conn, 8)
        magic, version, ack, seq, length = struct.unpack("<2sBBHH", header)
        check((magic, version, ack, seq) == (b"\xaa\x55", 2, cmd | 128, self.seq)
              and 1 <= length <= 1024, "unexpected response")
        reply = read_exact(conn, length + 2)
        check(binascii.crc_hqx(header[2:] + reply[:-2], 0xFFFF)
              == int.from_bytes(reply[-2:], "little"), "reply CRC16")
        if cmd != DATA or reply[0] != OK:
            log("cmd", cmd, "seq", seq, "status", reply[0])
        check(reply[0] == expected, f"expected status {expected}, got {reply[0]}")
        if expected != OK or cmd not in (INFO, BEGIN):
            check(length == 1, "unexpected reply payload")
        return bytes(reply[1:-2])

    def info(self, conn):
        data = self.request(conn, INFO, b"\0")
        check(data.startswith(b"\x0dSTM32H757-CM7") and len(data) >= 34, "model")
        run, target, active, pending, flags, trials = data[-6:]
        check(run in (0, 1) and target == 1 - run and
              data[-20:-6] == words(BASE[target]) + b"\x09SOIP v2.0", "layout")
        log("run target active pending flags trials", *data[-6:])
        return run, target, active, pending, flags, trials

    def confirmed(self, conn, slot):
        run, target, active, _, flags, trials = self.info(conn)
        check(run == active == slot and flags == trials == 0, "not confirmed")
        return target

    def begin(self, conn):
        token = self.request(conn, BEGIN, words(time.time_ns() & 0xFFFFFFFF))
        check(len(token) == 4 and any(token), "invalid token")
        return token

    def start(self, conn, target, image, invalid_crc=False):
        token = self.begin(conn)
        crc = zlib.crc32(image) ^ int(invalid_crc)
        log("target", "AB"[target], "bytes", len(image), f"CRC32 {crc:08X}")
        params = token + words(BASE[target], len(image))
        self.request(conn, ERASE, params)
        self.request(conn, START, params + words(crc))
        return token, crc

    def transfer(self, conn, slot, image, case):
        target = self.confirmed(conn, slot)
        if case == "negative":
            token = self.begin(conn)
            self.request(conn, ERASE, token + words(BASE[target], CAPACITY + 1), PARAM)
            self.confirmed(conn, slot)
            token, _ = self.start(conn, target, image)
            self.request(conn, DATA, token + words(0) + image[:CHUNK], BAD_IMAGE)
            self.request(conn, END, token, SESSION)
            self.confirmed(conn, slot)
            return

        token, crc = self.start(conn, target, image, case == "crc")
        for offset in range(0, len(image), CHUNK):
            packet = token + words(offset) + image[offset:offset + CHUNK]
            self.request(conn, DATA, packet)
            if offset == 15 * CHUNK:
                if case == "disconnect":
                    log("interrupt after 8192 bytes")
                    return token
                if case == "power":
                    log("POWER WINDOW OPEN, cycle power within 60 seconds")
                    self.server.settimeout(150)
                    with self.connect() as fresh:
                        self.confirmed(fresh, slot)
                        self.request(fresh, END, token, SESSION)
                    return

        check(case in ("upgrade", "crc"), "image too small for interruption")
        self.request(conn, END, token)
        self.request(conn, VERIFY, token + words(crc), BAD_IMAGE if case == "crc" else OK)
        if case == "crc":
            self.confirmed(conn, slot)

    def trial(self, slot):
        with self.connect() as conn:
            run, _, active, pending, flags, trials = self.info(conn)
            check(run == pending == slot and active == 1 - slot and
                  flags == 1 and trials == 2, "unexpected trial")
            self.request(conn, BEGIN, words(1), BUSY)
            time.sleep(53)
            self.confirmed(conn, slot)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", required=True)
    parser.add_argument("--peer", required=True)
    parser.add_argument("--port", type=int, default=5000)
    parser.add_argument("--running", choices="AB", required=True)
    parser.add_argument("--write", type=Path, help="image for destructive test")
    parser.add_argument("case", choices=("info", "negative", "disconnect",
                                       "power", "crc", "upgrade"))
    args = parser.parse_args()
    slot = "AB".index(args.running)
    if args.case != "info":
        check(args.write is not None, "specify --write image.bin")
        image = args.write.read_bytes()
        check(8192 <= len(image) <= CAPACITY, "test image size")
        sp, pc = struct.unpack_from("<II", image)
        # The negative case intentionally supplies the other slot's vectors.
        base = BASE[slot if args.case == "negative" else 1 - slot]
        check(sp == 0x20020000 and pc & 1 and base < pc < base + len(image),
              "incorrect test image for selected case")

    with socket.socket() as server:
        server.bind((args.bind, args.port))
        server.listen(1)
        server.settimeout(45)
        board = Board(server, args.peer)
        with board.connect() as conn:
            if args.case == "info":
                board.confirmed(conn, slot)
            else:
                token = board.transfer(conn, slot, image, args.case)
                if args.case == "upgrade":
                    board.trial(1 - slot)
        if args.case == "disconnect":
            with board.connect() as conn:
                board.confirmed(conn, slot)
                board.request(conn, END, token, SESSION)
        if args.case == "power":
            log("PASS reconnect and slot checks; verify power cycle separately")
        else:
            log("PASS", args.case)


if __name__ == "__main__":
    main()
