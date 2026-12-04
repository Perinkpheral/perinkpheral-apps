#!/usr/bin/env python3
"""Probe a MeshCore node over the companion TCP protocol.

The TCP transport frames every packet: the device sends 0x3E, then a
uint16 little-endian payload length, then the payload; a command goes
out as 0x3C, uint16 LE length, frame. Bytes without the framing are
ignored by the firmware, which is why a raw APP_START gets no answer.

Usage: tools/meshcore/probe.py [host] [port]
"""
import socket
import sys
import time

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.1.61"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 5000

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
    sock = socket.create_connection((HOST, PORT), timeout=5)
    buf = b""

    def send(frame):
        sock.sendall(b"\x3c" + len(frame).to_bytes(2, "little") + frame)

    def read(seconds):
        nonlocal buf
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

    read(1)
    send(bytes([1, 0, 0, 0, 0, 0, 0, 0]) + b"perinkpheral")  # APP_START
    read(3)
    send(bytes([0x16, 0x03]))  # DEVICE_QUERY
    read(3)
    send(bytes([0x1F, 0x00]))  # GET_CHANNEL 0
    read(3)
    send(bytes([0x0A]))  # GET_MESSAGE
    read(3)
    send(bytes([0x14]))  # BATTERY
    read(3)
    sock.close()


if __name__ == "__main__":
    main()
