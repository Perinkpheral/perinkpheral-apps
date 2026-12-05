#!/usr/bin/env python3
"""Builds the mocked node answers for the meshcore tests.

The bytes follow the MeshCore companion protocol as the node frames it over
TCP: 0x3E, a uint16 little-endian length, the payload. The frames are the
ones the app parses (docs/meshcore-integration.md); their shapes are the ones
the node at 192.168.1.61:5000 gave, captured with tools/meshcore/probe.py
--dump, and the messages stand in for the traffic the queue may hold. Run it
to refresh tests/meshcore/responses.bin:

    python3 tools/meshcore/make-mocks.py

It writes tests/meshcore/mocks.json, which points the simulator at
tests/meshcore/responses.bin, the byte stream itself.
"""
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parents[2] / "tests" / "meshcore"
NODE = "tcp://192.168.1.61:5000"
NOW = 1780000000  # the clock the test scenarios start at


def frame(op, payload=b""):
    body = bytes([op]) + payload  # the opcode is the first byte of the payload
    return b"\x3e" + struct.pack("<H", len(body)) + body


def pad(text, size):
    raw = text.encode("utf-8")
    assert len(raw) <= size, text
    return raw + b"\x00" * (size - len(raw))


# APP_START answers SELF_INFO: the radio's own state and its name. The name
# runs to the end of the frame with no NUL after it, as the node sends it;
# the key and the location are the node's own and are left out (the app
# passes both over), the rest is as captured.
self_info = frame(
    0x05,
    bytes([1, 22, 22])  # advertising, tx power, max tx
    + bytes(range(32))  # the public key
    + struct.pack("<II", 0, 0)  # no location
    + bytes([1, 0, 0, 1])  # acks, location, telemetry, manual contacts
    + struct.pack("<II", 868856, 62500)  # 868.856 MHz, 62.5 kHz, in thousandths
    + bytes([7, 7])  # spreading factor, coding rate
    + b"GrakovNe",
)

# DEVICE_QUERY answers DEVICE_INFO: firmware 3 and after carries the rest,
# and this firmware appends two bytes of its own after the version.
device_info = frame(
    0x0D,
    bytes([0x0E, 0xAF, 0x28])  # firmware version, max contacts, max channels
    + struct.pack("<I", 0x00080F5E)  # pin
    + pad("04-12-2026", 12)
    + pad("Heltec V4.3 OLED", 40)
    + pad("v1.19-meshcore.spb.", 20)  # the version reaches its last byte
    + bytes([0, 1]),  # the two bytes the firmware appends, which the app passes over
)

# After the device info the node sends a frame of its own (0x18) that this
# app does not know; it must be passed over like the pushes below.
channel_status = frame(0x18, bytes([1, 0xAD, 0xFF, 0xB7, 0x12, 3, 0, 0, 0, 0x62, 1, 0, 0]))

# GET_CHANNEL answers CHANNEL_INFO: the slot and the 32-byte name.
channels = [
    frame(0x12, bytes([0]) + pad("Public", 32)),
    frame(0x12, bytes([1]) + pad("Test", 32)),
]


def channel_msg_v3(snr, idx, path, at, text):
    body = text.encode("utf-8")
    return frame(
        0x11,
        struct.pack("<bBB", snr, 0, 0)  # the signal, the reserved bytes
        + struct.pack("<BBB", idx, path, len(body))
        + struct.pack("<I", at)
        + body,
    )


def channel_msg_old(idx, path, at, text):
    body = text.encode("utf-8")
    return frame(
        0x08,
        struct.pack("<BBB", idx, path, len(body)) + struct.pack("<I", at) + body,
    )


def contact_msg_v3(snr, key, path, at, text):
    body = text.encode("utf-8")
    return frame(
        0x10,
        struct.pack("<bBB", snr, 0, 0)
        + key
        + struct.pack("<BB", path, len(body))
        + struct.pack("<I", at)
        + body,
    )


# GET_MESSAGE answers in the order the queue held them; the app keeps the
# newest first, so the stream runs oldest to newest. A path byte of 0xFF is
# a direct arrival, 0x83 and 0x88 are pushes the app must pass over.
messages = [
    channel_msg_old(1, 0x01, NOW - 10800, "Сообщения до третьей версии протокола"),
    channel_msg_v3(-12, 0, 0x03, NOW - 7200, "Кто-нибудь в Питере слышит этот канал?"),
    contact_msg_v3(22, bytes.fromhex("a1b2c3d4e5f6"), 0xFF, NOW - 3600, "Личка в личку, ответь пожалуйста"),
    channel_msg_v3(30, 0, 0x02, NOW - 600, "Привет! Это сообщение на весь канал, чтобы проверить список и экран сообщения"),
]

stream = b"".join(
    [self_info, device_info, channel_status]
    + channels
    + messages
    + [frame(0x0A), frame(0x83), frame(0x88, b"\x01\x02\x03"), frame(0x0C, struct.pack("<BBII", 0x3D, 0x10, 150, 3169))]
)

(HERE / "responses.bin").write_bytes(stream)
(HERE / "mocks.json").write_text('{\n  "%s": { "file": "responses.bin" }\n}\n' % NODE)
print(f"{HERE}/responses.bin: {len(stream)} bytes")
