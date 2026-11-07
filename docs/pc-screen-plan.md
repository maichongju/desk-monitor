# PC screen mode (plan, not decided)

Status: idea, nothing built. Written 2026-11-06. Items marked **Open** are not decided.

## Goal

Add one extra mode in which the PC draws the whole display and the board only shows it, like a second monitor (the Corsair Xeneon Edge model). The mode can be turned on and off. Everything that exists stays as it is: the board keeps its own pages, and the PC agent keeps its telemetry and settings roles.

## Principles

- **Optional.** Off by default. Off, or PC link lost, means the board shows its normal pages.
- **Additive.** No change to existing pages, settings keys or the existing messages. New messages only.
- **Gated.** Frames and touch need `full` access (paired agent). Unpaired agents cannot start the mode.
- **Dumb board.** The board decodes and shows frames and reports touch. The agent decides what things mean.

## Design sketch

| Part | Plan |
|---|---|
| Panel | 452x1280 portrait. Frame size is fixed to it. |
| Transport | Binary WebSocket messages on the existing PC link. Keep text messages for control. |
| Codec | JPEG (the ESP32-P4 has a hardware JPEG decoder). Later: dirty rectangles, lower quality while moving. |
| Update rate | The agent sends only when the picture changed. Cap about 15 fps. |
| Touch | Board sends down/move/up with x, y. Agent interprets them. |
| Mode control | A switch on the device (Settings > PC) and a message from the agent. |
| Fallback | Link lost for a few seconds, or mode off: show the normal home page. |

New messages (names are placeholders): `screen.start`, `screen.stop`, `screen.frame` (binary), `touch` (board to agent), `screen.state`.

## Content sources (agent side)

1. **Agent-drawn pages.** The agent renders its own layouts: now playing (Windows media session), pinned icons with actions, clock, and so on.
2. **Capture.** Mirror a monitor or a window with Windows Graphics Capture, letterboxed or cropped to portrait.

**Open:** which comes first. Agent-drawn pages are cheaper and match the calm design; capture is more general.

## Phases

1. **Transport.** Binary frame message, hardware JPEG decode on the board, mode on/off, fallback. Static test image from the agent. Done when: the image shows on the simulator, and a frame rate is measured on the real board.
2. **Touch back.** Touch events to the agent. Done when: the agent logs correct coordinates, including after rotation.
3. **Agent-drawn pages.** A small renderer in the agent, now playing and pins as the first two pages, actions from touches (launch, mute, media keys). Actions behind `full` access.
4. **Capture source.** Monitor or window capture feeding the same frame path.
5. **Link security.** TLS or J-PAKE, because screen content on a plain WebSocket is readable on the LAN.

Phases 1 and 2 are the minimum to judge whether the idea works.

## Risks and unknowns

- **Wi-Fi throughput** on the real board (Wi-Fi goes through the C5 companion chip). This sets the frame rate and may force smaller frames or lower quality. Measure first.
- **Decode and display path:** hardware JPEG into the display buffer without tearing, and how it shares memory with LVGL. Needs the real board; the simulator cannot show it.
- **Latency of touch** over Wi-Fi to the PC and back. Fine for buttons, poor for drawing or dragging.
- **Power and heat** of a continuous stream on the board.
- **The simulator** needs its own frame path (software decode) so the feature can be developed before the board runs it.

## Open decisions

- Agent-drawn pages first, or capture first.
- How the agent renders its pages (Go drawing library, or a headless page rendered to an image). Weigh against the agent's settings UI choice, which may be a local web page.
- Whether touch should also click through to the PC in capture mode.
- Where the mode is switched on the device (a Settings entry, a gesture, or both).
- Whether audio-reactive or animated content is in scope.
- Album art handling: agent resizes, board needs no cache in this mode.

## Related

- `architecture.md` for layers and the PC link.
- `pc-agent/README.md` for pairing and access levels.
