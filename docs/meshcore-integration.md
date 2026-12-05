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
  "Heltec V4.3 OLED", version "v1.19-meshcore.spb." (the dot is in the
  node's own string), firmware build "04-12-2026", and this firmware
  appends two bytes of its own after the version, which the app passes
  over. The name in SELF_INFO runs to the end of the frame with no NUL
  after it.
- GET_CHANNEL (0x1F 0x00) answers CHANNEL_INFO (0x12): the name is
  "Public", with the 16-byte secret at the end.
- BATTERY (0x14) answers BATTERY (0x0C): 4157 mV, 150 of 3169 KB used.
- GET_MESSAGE (0x0A) answers with the queued messages: CHANNEL_MSG_RECV_V3
  (0x11) carries SNR (x4), channel index, timestamp and text;
  NO_MORE_MSGS (0x0A) when the queue is empty; MESSAGES_WAITING (0x83)
  is the push that says to poll. Note that GET_MESSAGE consumes the
  message from the queue.
- 0x88 frames are RF log data and can be ignored.

## How it is wired now

2026-12-05: the OS itself carries the TCP connection (perinkpheral-os,
docs/decisions/0014-tcp-exchange.md, firmware 0.4.0): `raw_tcp_send()`
makes one exchange - connect, send, receive to `app_on_data()`, close.
The app sends all its framed commands in one write and parses the framed
answers of the same exchange; a HTTP-to-MeshCore bridge daemon on the LAN
was considered and not chosen.

- The exchange asks for everything at once: APP_START, DEVICE_QUERY,
  eight GET_CHANNEL, eight GET_MESSAGE and BATTERY, about 103 bytes of
  the 512 the exchange allows, with quiet 400 ms and listen 3000 ms.
- The answer ends on the peer's close or on the quiet silence; the app
  validates it by the frame lengths, since HOST_DATA_LAST only says the
  exchange is over, not that the node is done talking.
- Tests: tests/meshcore and tests/meshcore-filtered replay recorded
  bytes (tests/meshcore/responses.bin, built by tools/meshcore/
  make-mocks.py from the node's own answers plus the message frames the
  protocol allows). Nothing replays GET_MESSAGE against the real node:
  it consumes the queue, so the probe sends it only with --messages.
- The last answer is kept in the app's store, but only the frames the
  app acts on (the pushes - RF logs, advertisements - change no screen
  and are left out to leave the store room). On the next focus the kept
  frames are parsed again, so the screen survives an unload.
