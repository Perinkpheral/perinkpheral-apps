#!/usr/bin/env python3
"""Probe a MeshCore node over the companion TCP protocol.

The TCP transport frames every packet: the device sends 0x3E, then a
uint16 little-endian payload length, then the payload; a command goes
out as 0x3C, uint16 LE length, frame. Bytes without the framing are
ignored by the firmware, which is why a raw APP_START gets no answer.

Usage: tools/meshcore/probe.py [host] [port] [--messages] [--dump FILE]

By default the probe asks only what changes nothing on the node:
APP_START, DEVICE_QUERY, GET_CHANNEL and BATTERY. GET_MESSAGE (0x0A)
takes a message out of the node's queue, so it is sent only with
--messages, and never while the node may carry messages for its user.

--dump FILE writes every frame the node answers, framed the way it
arrives (0x3E, the length, the payload), one stream: the bytes to keep
as a mock file for the simulator.
"""
import socket
import sys
import time

TYPES = {
    0x00: "OK",
    0x01: "ERROR",
    0x05: "SELF_INFO",
    0x06: "MSG_SENT",
    0x07: "CONTACT_MSG_RECV",
    0x08: "CHANNEL_MSG_RECV",
    0x0A: "NO_MORE_MSGS",
    0x0C: "BATTERY",
    0x0D: "DEVICE_INFO",
    0x10: "CONTACT_MSG_RECV_V3",
    0x11: "CHANNEL_MSG_RECV_V3",
    0x12: "CHANNEL_INFO",
    0x1B: "CHANNEL_DATA_RECV",
    0x80: "ADVERTISEMENT",
    0x82: "ACK",
    0x83: "MESSAGES_WAITING",
    0x88: "LOG_DATA",
}


def text(data):
    return "".join(chr(c) if 32 <= c < 127 else "." for c in data)


def cstr(data):
    """A null-padded fixed field as plain UTF-8 text."""
    return data.split(b"\x00")[0].decode("utf-8", "replace").strip()


def describe(kind, frame):
    """Print the few fields the app will need, one line per field."""
    if kind == 0x05 and len(frame) >= 58:  # SELF_INFO
        print("    name", cstr(frame[58:]))
    elif kind == 0x0D and len(frame) >= 80:  # DEVICE_INFO
        print("    model", cstr(frame[20:60]))
        print("    version", cstr(frame[60:80]))
    elif kind == 0x0C and len(frame) >= 11:  # BATTERY
        mv = int.from_bytes(frame[1:3], "little")
        used = int.from_bytes(frame[3:7], "little")
        total = int.from_bytes(frame[7:11], "little")
        print("    {} mV, {} of {} KB used".format(mv, used, total))
    elif kind == 0x12 and len(frame) >= 34:  # CHANNEL_INFO
        print("    name", cstr(frame[2:34]))
    elif kind in (0x08, 0x11):  # channel message, standard and V3
        if kind == 0x11:
            snr = frame[1] - 256 if frame[1] > 127 else frame[1]
            print("    snr {:.2f} dB, channel {}".format(snr / 4, frame[4]))
            off = 4
        else:
            off = 1
        stamp = int.from_bytes(frame[off + 3 : off + 7], "little")
        print("    stamp {} {}".format(stamp, repr(text(frame[off + 7:]))))


def main():
    args = sys.argv[1:]
    with_messages = "--messages" in args
    args = [a for a in args if a != "--messages"]
    dump = None
    if "--dump" in args:
        at = args.index("--dump")
        dump = args[at + 1]
        del args[at : at + 2]
    host = args[0] if args else "192.168.1.61"
    port = int(args[1]) if len(args) > 1 else 5000

    sock = None
    for attempt in range(6):  # the node's radio sleeps; the link comes and goes
        try:
            sock = socket.create_connection((host, port), timeout=10)
            break
        except OSError:
            if attempt == 5:
                raise
            time.sleep(5)
    buf = b""
    kept = bytearray()

    def send(frame):
        sock.sendall(b"\x3c" + len(frame).to_bytes(2, "little") + frame)

    def read(seconds):
        nonlocal buf, kept
        sock.settimeout(0.5)
        end = time.time() + seconds
        while time.time() < end:
            try:
                data = sock.recv(4096)
            except socket.timeout:
                continue
            if not data:
                print("    connection closed")
                return
            buf += data
        while True:
            start = buf.find(b"\x3e")
            if start < 0:
                buf = b""
                break
            buf = buf[start:]
            if len(buf) < 3:
                break
            size = int.from_bytes(buf[1:3], "little")
            if size > 300:  # not a frame marker after all
                buf = buf[1:]
                continue
            if len(buf) < 3 + size:
                break
            frame = buf[3 : 3 + size]
            buf = buf[3 + size :]
            kind = frame[0]
            print(TYPES.get(kind, hex(kind)), len(frame))
            describe(kind, frame)
            kept += b"\x3e" + len(frame).to_bytes(2, "little") + frame

    read(2)
    send(bytes([1, 0, 0, 0, 0, 0, 0, 0]) + b"perinkpheral")  # APP_START
    read(6)
    send(bytes([0x16, 0x03]))  # DEVICE_QUERY
    read(6)
    send(bytes([0x1F, 0x00]))  # GET_CHANNEL 0
    read(6)
    if with_messages:
        send(bytes([0x0A]))  # GET_MESSAGE
        read(6)
    send(bytes([0x14]))  # BATTERY
    read(6)
    sock.close()
    if dump is not None:
        with open(dump, "wb") as written:
            written.write(kept)
        print("dumped", len(kept), "bytes to", dump)


if __name__ == "__main__":
    main()
