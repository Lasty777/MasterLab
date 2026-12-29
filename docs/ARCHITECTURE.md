# MasterLab source map

## Getting oriented

Start with [the project model](../src/model.hpp). Both the desktop editor and the command-line client use it. Check mixer changes in playback and offline renders. For a new command, cover read access, edits, file permissions, rollback and JSON validation. Keep the two localized user guides in sync.

## Processes and entry points

| Target | Entry | Responsibility |
| --- | --- | --- |
| MasterLab | [main.cpp](../src/main.cpp) | SDL window and audio, UI loop, editing, local connection and export jobs |
| MasterLabHost | [host/main.cpp](../src/host/main.cpp) | Inspect or run a plug-in outside the window process |
| MasterLabHost32 | Same target compiled with a 32-bit Windows toolchain | Bridge 32-bit Windows plug-ins to the 64-bit studio |
| MasterLabIO | [driver/server.cpp](../src/driver/server.cpp) | Optional Windows ASIO driver process |
| MasterLabCtl | [control/cli.cpp](../src/control/cli.cpp) | CLI, offline jobs and MCP over standard input/output |
| ffmpeg | [build-converter.sh](../tools/build-converter.sh) | Local media conversion in a separate process |

## Editing and sound

1. [Project, Track, Bus, Clip and Edit](../src/model.hpp) define the session and selection. Keep IDs stable across edits. Adding or removing elements can invalidate vector references. Use IDs in deferred actions and resolve them again before writing.
2. [Project operations](../src/ui/project.cpp) manage history, saving and publication. [Storage](../src/storage.cpp) reads and writes project JSON. A project stores references to media. Collecting a project creates a separate portable copy.
3. [Media](../src/audio/media.cpp) decodes stereo samples and builds resolution levels for waveform drawing. Long sources can use a mapped backing store. UI zoom never modifies the audio.
4. [Transport](../src/audio/transport.cpp) schedules playback and delivers meter data to the UI. [MixGraph](../src/audio/graph.cpp) is shared by playback and rendering. Test both paths when changing latency, sends, mute logic or processing order.
5. [Device descriptions](../src/devices.cpp), [DSP](../src/audio/dsp.cpp) and [metering](../src/audio/meter.cpp) cover built-in processing. [Render](../src/audio/render.cpp) and the [queue](../src/audio/render_queue.cpp) own offline output.
6. [VST2](../src/host/vst2.cpp) and [VST3](../src/host/vst3.cpp) share a [host protocol](../src/host/protocol.hpp). Keep both host architectures and all clients synchronized when the protocol changes. Only load trusted plug-ins. A process boundary helps recover from a crash and does not sandbox plug-in code.

## User interface

[Studio](../src/ui/studio.hpp) owns window state. [The frame loop](../src/ui/studio.cpp), [drawing primitives](../src/ui/canvas.cpp) and [render backend](../src/ui/native_draw.cpp) are separate from signal processing. Use [the menu](../src/ui/menu.cpp) to find a shortcut or command and follow the callback into the feature module. Keep Russian and English text together. [Timeline](../src/ui/timeline.cpp), [overview](../src/ui/overview.cpp) and [navigation math](../src/ui/navigation.hpp) are a small example of this split.

## Script control

Start at [the command catalog](../src/control/catalog.cpp), then [the protocol](../src/control/protocol.cpp) and [session](../src/control/session.cpp). [Offline](../src/control/offline.cpp) and [MCP](../src/control/mcp.cpp) are adapters. A client can read project state and request a versioned change. The [proposal path](../src/control/proposal.cpp) supports audition and review. Live access starts disabled. File operations use an exchange directory.

## Checks

See [verification notes](TESTS.md) and [the hidden-window integration tests](../src/ui/selftest.cpp). To add a reproducible UI state, extend [the screenshot fixtures](../src/ui/qa.cpp). Test audio should be deterministic signals, impulses and noise. The manuals use screenshots of the application with test data.
