# MeshCore: brief for the TCP integration (2026-12-05)

This brief is for the agent that finishes `apps/meshcore`. It replaces the
"blocker" and "decision" sections of `meshcore-integration.md`: the blocker
is lifted. Everything else in that file (framing, commands, what the node
answered) still holds, and `meshcore-design.md` is still the frozen design.

## Where things stand

- Perinkpheral OS gained one new call, `raw_tcp_send()`. It is on `main`
  of `../perinkpheral-os` and released as firmware 0.4.0 (2026-12-05).
- The application was unblocked as early as possible: the call went
  through several rounds of review and all automated checks, but small
  fixes to the firmware side may still follow.
- The contract of the call is accepted and is not expected to change.
  Behaviour around the edges (failure codes in rare cases, tool checks)
  may still be corrected.
- Nothing has been run on the device. The simulator and the host tests are
  the only places the call has worked. Do not claim device behaviour.

## Before you start

1. `../perinkpheral-os` must contain the call: `main` at or after the
   release `v0.4.0`, or the branch `feature/tcp-exchange`, which has the
   same content. Check with
   `grep -c raw_tcp_send ../perinkpheral-os/sdk/host/net.h` (not 0). Do
   not switch its branch, do not edit, commit or reset anything there:
   another agent may be working in that checkout.
2. If a tool fails to compile something under `../perinkpheral-os` (the
   simulator, the stand-in), it may have caught that checkout in the middle
   of an edit. Wait a minute and run it again once. If it still fails,
   stop and report the exact error; do not try to fix the OS.
3. `export WASI_SDK_PATH=~/opt/wasi-sdk-34.0-arm64-macos`.

## What the call is

One call is one exchange: the OS connects, sends your bytes, delivers what
the node sends back to `app_on_data()`, and closes the connection. There is
no socket, no open connection, and no way to receive pushed data between
exchanges.

```c
int32_t raw_tcp_send(int32_t tag, const char *address, int32_t address_length,
                     const void *data, int32_t data_length,
                     int32_t quiet_ms, int32_t listen_ms);
```

The full contract is the comment above this declaration in
`../perinkpheral-os/sdk/host/net.h`. Read it before writing code. The guide
section "TCP exchanges" (`../perinkpheral-os/docs/guide/source/guide.html`)
says the same for application authors. In short:

- `address` is `tcp://host:port`. The port is required. Use the setting:
  `"{{node}}"` as the whole address.
- `data` is at most 512 bytes, sent as they are.
- The answer comes to `app_on_data(tag, data, length, flags, status)` in
  pieces of at most 1024 bytes, with `status` 0. At most 64 KB in total.
- The answer ends, with `HOST_DATA_LAST`, at the first of: the node closes
  the connection; no byte for `quiet_ms`; `listen_ms` passed.
  `quiet_ms` is 50..`listen_ms` (or 0 to listen for all of `listen_ms`);
  `listen_ms` is 50..10000.
- `HOST_DATA_LAST` means the OS stopped listening. It does not mean the
  node finished. Parse by frame length and count the answers you expect.
- A failure arrives as `HOST_DATA_FAILED` with a `HOST_FAILED_*` code in
  `status`, and discards earlier pieces of that answer.
- The answer is always raw. `app_on_document()` and `app_on_picked()` are
  never called for it.
- Tags come from `HOST_REQUEST_FIRST` upward, shared with `http_send()`.
  At most 16 requests wait at once.
- The OS never repeats an exchange. If an answer is lost, the application
  decides whether to ask again.

## Manifest

```json
"hosts": ["{{node}}"],
"polls": [{ "every": "{{refresh}}" }],
"settings": [
  { "key": "node", "type": "url", "title": "Node address", "required": true }
]
```

- A `url` setting accepts `tcp://192.168.1.61:5000`.
- `hosts` must list the destination with its port: `"{{node}}"`, or a
  literal `"192.168.1.61:5000"`. An entry without a port allows no TCP.
- The poll has no URL: it is a refresh poll. When it is due the OS calls
  `app_on_data(0, ...)` and the application starts its exchange there.
  This is the only way to get periodic work.
- The module must export `app_on_data`; the build refuses a package that
  calls `raw_tcp_send` without it. The build sets the firmware minimum to
  0.4.0 by itself. Firmware 0.3.0 is already released without the
  call, so the application's own version must begin with `0.4.` (the
  catalog rule: `X.Y` is the OS version it is compatible with).

## How to use it for MeshCore

- Wrap every command: `0x3C`, length as uint16 little-endian, payload.
  Answers come as `0x3E`, uint16 LE length, payload.
- The node accepts several commands written in a row. Put all commands of
  one refresh into one `data` (measured: five commands, five answers, 274
  bytes, the last 190 ms after the write). One exchange per refresh, not
  one per command.
- A frame can be split across two pieces, and one piece can hold several
  frames. Keep a small reassembly buffer across `app_on_data()` calls of
  one answer; reset it on `HOST_DATA_FIRST` and on `HOST_DATA_FAILED`.
- Skip `0x88` frames (RF log) and any frame type you did not ask for.
  They arrive unsolicited and are the reason an exchange can run to
  `listen_ms`.
- Start with `quiet_ms` 400 and `listen_ms` 3000. These worked from the
  simulator against the node. The radio is on for the whole exchange on
  the device, so do not raise them without a reason.
- The application instance is unloaded between answers and when it leaves
  the screen. Anything needed later goes to the store or the session, as
  for any application.

A minimal working example of the call, its manifest and a scenario:
`../perinkpheral-os/firmware/test/host/apps/tcp-exchange/` and
`../perinkpheral-os/firmware/test/sim/tcp-exchange/`.

## How to test

Build and check, from this repository:

```sh
./build.sh
../perinkpheral-os/tools/perinkpheral app-check apps --app meshcore
../perinkpheral-os/tools/perinkpheral sim-test tests
```

Simulator with mocks (the default way to work):

```sh
../perinkpheral-os/tools/perinkpheral sim apps/meshcore --mocks <mocks.json>
```

- A TCP mock is keyed by the address:
  `"tcp://192.168.1.61:5000": { "file": "answer.bin" }`. Use `"file"` for
  binary answers. Do not use `"request_body"` for MeshCore: it compares
  text and cannot match a command with a zero byte, which every framed
  command has. The mock is chosen by the address alone. A negative
  `"status"` is delivered as that failure (for example `-5`).
- With `--mocks`, nothing leaves the computer. An address without a mock
  gets `HOST_FAILED_NO_ANSWER`.
- Capture real answers once with `tools/meshcore/probe.py` and keep them
  as mock files. Then test against the files.
- In a `sim-test` scenario the setting is given in `"store"`:
  `"store": { "node": "tcp://192.168.1.61:5000" }`. See the example
  scenario named above and the existing folders under `tests/`.
- `app-check` inputs go to `apps/meshcore/test/check.json` (`store`,
  `mocks`); see `../perinkpheral-os/sdk/check/README.md`.

Simulator without `--mocks` talks to the real node from this computer,
through the same transport code the firmware uses. Use it only for a final
check, and only as the next section allows.

## Warnings

- **`GET_MESSAGE` (0x0A) removes the message from the node's queue.** A
  message read during a test is gone for the user. Never send it to the
  real node while developing. Develop message reading on mock files only.
  Against the real node send only read-only queries: `APP_START`,
  `DEVICE_QUERY`, `GET_CHANNEL`, `BATTERY`.
- Do not send anything to the real node that transmits on the mesh or
  changes its settings.
- Because the OS never repeats an exchange and `GET_MESSAGE` consumes, the
  application must store a message before it treats it as read, and must
  cope with an answer that was cut (`HOST_DATA_LAST` after a partial
  frame) or lost (`HOST_DATA_FAILED`).
- There is no TLS. The bytes travel in the clear on the local network.
- Do not edit `../perinkpheral-os`. If the SDK, the simulator or
  `app-check` looks wrong, write down what you ran, what you expected and
  what happened, and report it. A workaround in the application that
  hides an OS defect is worse than the report.
- Do not change the frozen design in `meshcore-design.md` to fit the
  transport. If the design needs something an exchange cannot give (data
  pushed by the node, a connection that stays open), report it; a
  subscription call was considered and deferred.
- Passing in the simulator is not passing on the device. Say "works in
  the simulator" and nothing stronger.
