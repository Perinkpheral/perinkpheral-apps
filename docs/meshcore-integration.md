# MeshCore node integration (state of 2026-12-05)

The design is frozen, see meshcore-design.md. The node is reachable and
speaks the MeshCore companion protocol over TCP at 192.168.1.61:5000.
tools/meshcore/probe.py talks to it and prints what came back.

## What the node answered

- The TCP transport frames every packet. Device to app: 0x3E, then a
  uint16 little-endian payload length, then the payload. App to device:
  0x3C, uint16 LE length, frame. Bytes without the framing are ignored
  by the firmware, which is why a raw APP_START gets no answer.
- APP_START (0x01) answers SELF_INFO (0x05): the device name is
  "GrakovNe".
- DEVICE_QUERY (0x16 0x03) answers DEVICE_INFO (0x0D): model
  "Heltec V4.3 OLED", version "v1.19-meshcore.spb", firmware build
  "04-12-2026".
- GET_CHANNEL (0x1F 0x00) answers CHANNEL_INFO (0x12): the name is
  "Public", with the 16-byte secret at the end.
- BATTERY (0x14) answers BATTERY (0x0C): 4157 mV, 150 of 3169 KB used.
- GET_MESSAGE (0x0A) answers with the queued messages: CHANNEL_MSG_RECV_V3
  (0x11) carries SNR (x4), channel index, timestamp and text;
  NO_MORE_MSGS (0x0A) when the queue is empty; MESSAGES_WAITING (0x83)
  is the push that says to poll. Note that GET_MESSAGE consumes the
  message from the queue.
- 0x88 frames are RF log data and can be ignored.

## The blocker

The perinkpheral applications can only speak HTTP: sdk/host/net.h gives
http_send() and manifest polls over http and https, with a hosts
allowlist. Raw TCP sockets are not available to an application, so the
app cannot talk to the node directly.

## Decision

2026-12-05: integration waits until the OS itself can carry the TCP
connection (an SDK and firmware change in perinkpheral-os). The app side
stays as it is until then. A HTTP-to-MeshCore bridge daemon on the LAN
was considered and not chosen.
