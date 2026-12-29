[MasterLab Studio](../README.md) / Verification

# Release checks

| Platform | Result | Scope |
| --- | --- | --- |
| Windows x64 | 68 of 68 passed | Production executable, virtual devices, extracted installer and portable ZIP |
| Linux x86-64 | 68 of 68 passed | Ubuntu 24.04 under WSL2, built with a glibc 2.35 target, packaged application tested after extraction |
| macOS | Cross-build only | Intel and Apple silicon binaries, bundle layout, ad hoc signature metadata and ZIP integrity |

The first run and migration from a preview profile use English. The studio test writes an older settings file with the former language default, checks the other settings, chooses Russian and reloads the file. The interface test switches both languages and checks the full-screen startup options. These tests use isolated data and synthetic signals.

## Run locally

Follow the [build instructions](BUILD.md) and place the matching video converter in the binary directory for full coverage. From the project root run

```sh
ctest --test-dir build -C Release --output-on-failure
```

For the packaged application run `MasterLab --selftest check` from its directory. An optional second argument is a local video with a test tone. For GPU rendering use `--selftest-gpu`. The hidden tests use a dummy audio driver. Use `SDL_VIDEODRIVER=dummy` on a headless Linux machine for the software renderer.

## Suite map

| Area | CTest names | Coverage |
| --- | --- | --- |
| Window, language and project history | `display`, `studio`, `interface`, `navigation`, `archive`, `library`, `project_media` | Full screen and restore, English first launch, migration from the old default, persistent language choice, zoom history, version recovery, renamed sources and collection. |
| Recording and monitoring | `recording`, `inputs`, `audio_interface`, `monitoring`, `replay`, `alignment` | Dummy recording, punch and loop timing, virtual ASIO, multi-input selection, cue routing, pre/post master capture, polarity and offsets. |
| Time and editing | `arrangement`, `session`, `linked`, `fades`, `warp`, `timing`, `clip_envelopes`, `envelope` | Clip placement and scene launches, linked changes, crossfades, stretch, tempo and meter maps, independent envelopes. |
| MIDI, instruments and mappings | `sequence`, `instruments`, `sampler`, `multisample`, `patterns`, `expression`, `midi_out`, `surface`, `tuning` | Events and note lifetimes, sampler loops and layers, pattern links, per-note expression, output messages, controller pickup and pitch edits. |
| Mixing and modulation | `routing`, `returns`, `balance`, `rider`, `automation_take`, `motion`, `macros`, `parallel`, `workers` | Bus routing, wet returns, channel measurements, gain automation, parameter recording, LFO timing, macro routing, parallel processing and scheduling. |
| VST hosts | `plugins`, `bridge`, `plug_preset` | Discovery and cache invalidation, loading, sidechains, MIDI events, parameter changes, preset import and state round trips. |
| DSP and repair | `dsp`, `signal`, `spectral`, `space`, `restoration`, `limiting`, `guard` | Filters and dynamics, spectral processing, room effects, channel isolation, noise reduction, reconstructed peaks, clipping and codec headroom. |
| Mastering and meters | `analyzer`, `inspection`, `quality`, `field_scan`, `imaging`, `references`, `mastering` | Loudness, spectrum, stereo width, mono loss, event timing, reference comparisons and mastering controls. |
| Rendering and media | `media`, `transform`, `stems`, `album`, `queue` | Decode and encode, media transforms, separation, cover art, album sequencing, queue snapshots and cancellation. |
| Transitions | `automix`, `dj_cues` | Tempo estimation, pair comparison, editable cues and set assembly. |
| Local control | `cli`, `control`, `control_audio`, `localwire` | Selection, command validation, offline copies, measurements, rendering, local communication and permissions. |
| Frame timing | `cadence` | Timer jitter, refresh limits from 6 to 240 FPS, overload response and recovery. |

## Integration checks

- **Plug-ins.** Windows tests used both VST2 and VST3 fixtures in 32-bit and 64-bit hosts. The [DPF Latency and Parameters examples](https://github.com/DISTRHO/DPF/tree/b2db699be0a10fb06690313ac5e097bfb4fe5d66/examples) also ran in both formats on Windows and Linux x86-64. Checks covered the Parameters editor, preset recall, undo, redo, restoring a saved instance and switching between A and B. The crash test uses a purpose-built fixture.
- **Media.** Both systems imported a synthetic MP4 with sound. The export checks covered 23 encoding presets. Tests of 12 lossy profiles included alignment and difference monitoring. Eleven album output modes were checked for artwork and duration. The 24-bit WAV and FLAC outputs were compared sample by sample against the master.
- **Control.** Scripts imported audio from video, added an EQ, adjusted loudness, saved a collected project, exported MP3 and WAV, and reopened the project in another process. Further cases covered linked tracks, patterns, layered samples, stereo measurement, AutoMix and relinking a renamed file. Checks compared input hashes before and after read-only operations.
- **Packaging.** The Windows installer ran in portable mode in a dedicated directory with a non-ASCII path. All 163 extracted files matched the portable folder by SHA-256. The ZIP contained the same files. No system registration was performed.

## Signal checks

| Input | Observation |
| --- | --- |
| Inter-sample peak test | Approximately −3.02 dBFS at the samples and −0.01 dBTP after interpolation |
| 400 Hz tone stretched from 3.0 s to 2.4 s | Frequency remained 400 Hz |
| Warped accent with a target of 1.350 s | Measured at 1.343 s and at 1.794 s after retiming to a 1.800 s target |
| Spectral edit of a 1 kHz component | −35.9994 dB for a −36 dB target. The 3 kHz component, other channel and samples outside the selection were unchanged |
| Noise reduction on a test mixture | Noise dropped 17.37 dB. The test tone amplitude changed from 0.4000 to 0.3993 |
| 11 kHz clipper input at 48 kHz | The 15 kHz alias fell from −8.59 dB at 1× to −97.04 dB at 8× |
| Recorded master with 192 samples of limiter delay | The virtual punch and loop recordings matched the expected output over 6,240 samples |

## Performance measurements

The following values come from a single development machine. They are useful for regression checks. Results on other hardware depend on the session, renderer, driver and background load.

With `MASTERLAB_BENCH_RENDER=1`, the GPU self-test compares identical prepared geometry and verifies the pixels. Each path ran 64 times per scene in alternating order at 1366 × 768 with Direct3D 11. These medians cover drawing the geometry only.

| Scene | Automatic texture addressing | Clamped addressing |
| --- | ---: | ---: |
| EQ | 3.05 ms | 0.84 ms |
| Sonogram | 2.32 ms | 0.79 ms |
| Mixer | 2.67 ms | 0.88 ms |
| Stereo display | 5.42 ms | 2.53 ms |
| 352 clips and 1,072 commands | 499.81 ms | 7.32 ms |

Set `MASTERLAB_TEST_CADENCE=1` for the full frame loop with synthetic playback and pointer movement. The result appears in `cadence.txt`. With adaptive limiting disabled, the GPU held 59.99–60 FPS and 30 FPS in low power mode. The software renderer observed 44–60 FPS and 29–30 FPS respectively.

An independent test of the six separation outputs on synthetic material measured a maximum absolute difference near 0.000065 after model preparation. Peak Windows process memory fell from 4,436 MiB to 1,799 MiB for that example.

## Remaining hardware checks

Run the app on real Macs, test Apple distribution signing and notarization, verify Windows setup, upgrade and removal in a clean environment, and repeat capture tests with physical audio interfaces and MIDI devices. Individual commercial plug-in compatibility requires testing with the licensed software. See the [release checklist](RELEASE.md).
