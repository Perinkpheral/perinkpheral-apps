# MeshCore design (approved, frozen)

The design was approved by the maintainer on 2026-12-05 and is frozen: do not
change any of the layout below without an explicit new request. The stub
screens (tests/meshcore/chats.png, message.png, node.png and
tests/meshcore-filtered/filtered.png) are the reference; later work only wires
the real MeshCore companion protocol behind them.

- The app is not fullscreen: the OS draws its header above the app surface,
  which is 400x260. The list and the node screen show "MeshCore" on the left
  of the OS header; the message screen shows only the channel name (#Public).
- The message list: two HOST_FONT_SMALL lines per row (channel and author,
  then the text cut with "..."), the chosen row on an inverted bar.
- The message screen: the sender ("Alice:") sits below the header area, its
  left edge aligned with the left edge of the text block so sender and text
  read as one block; the message text is centred horizontally and vertically
  in the area below the sender and above the buttons, and a tall message never
  rises above the sender. The facts line ("Thu 28 May 23:22 . 2 hops .
  SNR 7.5 dB") is at the bottom, centred, in HOST_FONT_SMALL, just above the
  button row. Note: app_draw_centered() takes a font id, not a ui size; the
  caption style is HOST_FONT_SMALL.
- Navigation: OK on a message opens the details; long UP or DOWN switches
  list and node; BACK goes details to list, node to list, list to the OS menu.
- The included-chats filter is the manifest setting "included" (a list, empty
  shows all), not a screen.
