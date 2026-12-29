<p align="center">
  <img src="docs/wordmark.svg" alt="MasterLab Studio 2.0" width="100%">
</p>

<p align="center">
  <strong>A desktop studio for recording, mixing and mastering</strong><br>
  Windows &nbsp;·&nbsp; Linux &nbsp;·&nbsp; macOS &nbsp; &nbsp; / &nbsp; &nbsp; VST2 + VST3 &nbsp;·&nbsp; MIDI &nbsp;·&nbsp; C++20
</p>

<p align="center">
  <a href="docs/START.md">Quick start</a> &nbsp; · &nbsp;
  <a href="docs/FEATURES.md">Features</a> &nbsp; · &nbsp;
  <a href="#scripting-and-ai">Scripting</a> &nbsp; · &nbsp;
  <a href="docs/BUILD.md">Build</a> &nbsp; · &nbsp;
  <a href="docs/TESTS.md">Tests</a>
</p>

[![MasterLab Studio showing the arrangement, EQ and master meters](assets/studio-EN.png)](assets/studio-EN.png)

## First session

MasterLab opens in English and fills the screen. To switch languages, open **Preferences → Interface → Language**. Your choice is saved on this device.

Drop audio or video onto a track. MasterLab extracts audio from video locally. Press **Space** to play and **Tab** to switch between the arrangement and scenes.

Record a few takes, comp the best passages and add effects to tracks or returns. Before export, compare the master with a loudness-matched reference and check for peaks.

| Task | Shortcut |
| --- | --- |
| Find a command by name | <kbd>Ctrl</kbd> + <kbd>K</kbd> |
| Blend two tracks in AutoMix | <kbd>F12</kbd> |
| Open the mastering assistant | <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>L</kbd> |
| Check loudness, peaks and stereo | <kbd>F6</kbd> |
| Export a mix or stems | <kbd>Ctrl</kbd> + <kbd>E</kbd> |
| Toggle full screen | <kbd>F11</kbd> |

## Inside the studio

<table>
  <tr>
    <td width="50%" valign="top">
      <a href="assets/view-patterns-EN.png"><img src="assets/view-patterns-EN.png" alt="Patterns and MIDI" width="100%"></a>
      <br><strong>Patterns and MIDI</strong><br>
      Program a rhythm step by step and edit linked copies across the arrangement.
    </td>
    <td width="50%" valign="top">
      <a href="assets/view-cues-EN.png"><img src="assets/view-cues-EN.png" alt="Transitions between tracks" width="100%"></a>
      <br><strong>Transitions between tracks</strong><br>
      Audition transition points in AutoMix, then bring the set into the arrangement.
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <a href="assets/view-sonogram-EN.png"><img src="assets/view-sonogram-EN.png" alt="Spectrum and sonogram" width="100%"></a>
      <br><strong>Spectrum and sonogram</strong><br>
      Freeze the display to pinpoint the time and frequency of a harsh resonance.
    </td>
    <td width="50%" valign="top">
      <a href="assets/view-review-EN.png"><img src="assets/view-review-EN.png" alt="Previewing edits" width="100%"></a>
      <br><strong>Previewing edits</strong><br>
      Compare the mix with a scripted edit. Listen to the difference before accepting it.
    </td>
  </tr>
</table>

## Scripting and AI

Press **Ctrl + Shift + Y** to grant a local assistant permission to inspect the open project, suggest edits or work with files. You choose the level of access and can audition a proposed mix before applying it.

To inspect a saved project from the command line, list its tracks without changing the file.

```sh
MasterLabCtl --project "Session.mlab" inspect tracks
```

[Equalizer](assets/Studio-EQ.json) · [AutoMix](assets/Studio-AutoMix.json) · [Stereo analysis](assets/Studio-Stereo.json) · [Command and MCP reference](assets/Control-EN.html)

## Running and testing

This repository contains source code. Packaged builds run without a development environment, Electron or Python. Use Help to open the [illustrated manual](assets/Guide-EN.html). In a source checkout, open the HTML file in a browser.

| Platform | Package | Version 2.0 checks |
| --- | --- | --- |
| Windows 10/11 x64 | Installer or ZIP | 68 of 68 tests, installer extraction |
| Linux x86-64 | DEB or tar.gz | 68 of 68 tests on Ubuntu under WSL2 |
| macOS 12+ | Universal for Apple silicon and Intel | Cross-compiled, on-device testing pending |

Windows packages are unsigned. The macOS app has an ad hoc signature and has not been notarized by Apple. Hardware and third-party plug-in compatibility varies by system.

<details>
<summary><strong>Build from source</strong></summary>

Install CMake 3.24+, Ninja, a C++20 compiler and the [platform dependencies](docs/BUILD.md).

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 3
```

The executables appear in `build/bin`. Prepare the converter as described in the guide, then run `ctest --test-dir build --output-on-failure`. Neural separation is a separate build step.

</details>

[Architecture](docs/ARCHITECTURE.md) · [Contributing](CONTRIBUTING.md) · [Release checklist](docs/RELEASE.md) · [Third-party notices](licenses/Third-party.txt)

The owner has not chosen a license for the original MasterLab code. Third-party components retain their own licenses.
