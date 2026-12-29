[MasterLab Studio](../README.md) / Features

# Studio workflows

Start with the [first session guide](START.md). Open **Help → User guide** for an illustrated walkthrough of the controls. The following shortcuts work in the desktop editor. **Ctrl + K** finds commands by name.

## Arrange and record

Drop a file onto the timeline. Audio clips reference the original media. When you import video, the local converter extracts audio. Use the File menu to choose a different audio stream.

| Shortcut | Task | What to expect |
| --- | --- | --- |
| Tab | Launch clips | Switch between the arrangement and quantized clips or scenes. Record a performance with F9. |
| Ctrl + Alt + V | Navigate | Drag the overview or its edges. Save up to four views in the current project. Use Z to zoom to a selection or loop and X to return. |
| Ctrl + Alt + T | Set tempo | Place tempo ramps, jumps and time signature changes. Import and export a MIDI tempo map. |
| Ctrl + R | Set up recording | Pick inputs, channels, count-in, punch or loop. Select multiple sources for multitrack capture. |
| Ctrl + Shift + R | Edit takes | Choose passages from multiple passes to assemble a new take. |
| Ctrl + Alt + C | Recall recent audio | Enable a temporary 15–120 second buffer before or after the master. Audition a selection and save it to a muted track. This records the mix only and is off by default. |
| Ctrl + Shift + F | Align tracks | Inspect correlation, polarity and timing offsets between recordings. |
| Ctrl + Alt + L | Link edits | Edit multiple microphone tracks together. |
| Ctrl + Alt + F | Shape transitions | Adjust fades and crossfades at clip boundaries. |
| Ctrl + Shift + W | Tune | Inspect the pitch of a monophonic part and preview corrections. |
| Ctrl + H | Repair | Select a time and frequency range. Compare band gain, noise reduction, click repair, hum removal, DC correction and declipping with the original. |

### Transitions between songs

Use **F12** to open AutoMix. Compare the candidate transition points using beat positions, low-frequency energy, transients and level. Listen to the overlap and change the cues for each pair before applying the set. The result remains editable on the timeline. **Ctrl + Shift + X** opens the A/B crossfader.

## Instruments and automation

| Shortcut | Task | What to expect |
| --- | --- | --- |
| Ctrl + Shift + P | Play notes | Use the computer keyboard. Z and X change octaves here. |
| Ctrl + Alt + P | Program patterns | Place up to 128 steps across 64 instrument rows, vary loop lengths and link copies. |
| Ctrl + Alt + J | Map samples | Set key ranges, velocity fades, round robin and release triggers. Supports up to 1,024 zones and 64 voices. SFZ import reports unsupported elements. |
| Ctrl + Alt + M | Edit expression | Shape per-note pitch, pressure and timbre. The receiving instrument must support the relevant messages. |
| Ctrl + Alt + E | Draw envelopes | Set independent loops on audio and MIDI clips. Compare and render changes. |
| A | Edit automation | Draw lanes for channel controls, sends, devices and plug-in parameters. |
| Ctrl + Alt + A | Record automation | Capture gestures from faders, macros, MIDI or supported plug-in editors in Touch or Latch mode. |
| Ctrl + M | Assign macros | Map one control to multiple parameters. |
| Ctrl + Shift + U | Modulate | Route an LFO, custom curve or envelope follower and record the result to a lane. |
| Ctrl + Alt + K | Map controllers | Assign keyboard and MIDI actions, banks, pickup and encoder modes. |
| Ctrl + Shift + O | Send MIDI | Select output devices and configure timing and synchronization. |

## Mix and monitor

- **Ctrl + F** opens the device browser. Use **Preferences → VST plug-ins** to set scan folders, exclude a device or refresh the catalog. VST2 and VST3 run in separate processes. The Windows build includes a 32-bit host. Use trusted plug-ins. Process isolation helps recover from a crash but does not restrict file or network access.
- **Ctrl + Alt + S** manages sends and returns. Route parallel compression, delay and reverb through up to 12 return buses. Use sidechains to trigger dynamics from a separate source.
- **Ctrl + Alt + G** compares channels and suggests trim changes from measured levels. Compare A/B and check the master before committing. **Ctrl + Alt + R** adjusts level by phrase.
- **Ctrl + Shift + H** opens monitoring controls. Use the available channel pairs for main and cue outputs. Calibrate timing with a physical loopback only when the hardware is connected correctly.
- **Ctrl + Shift + B** shows processing time and latency by channel. On older machines start with a 512 or 1,024 sample buffer, low power mode and a 30 FPS limit. Freeze heavy tracks before reducing the buffer.

## Check the master

Start with **Ctrl + Shift + L** for the mastering assistant. Compare at matched loudness before accepting a change. The equalizer, compressor, spectral dynamics, multiband processing, saturation, stereo tools, clipper and limiter can also be edited individually.

| Shortcut | Task |
| --- | --- |
| Ctrl + Alt + I | Examine the stereo field, mono compatibility and correlation across nine bands. |
| F6 | Scan the full mix. Locate events on the timeline and export measurement reports. |
| F7 | Compare up to four saved variants. |
| F8 | Preview encoding, level shifts and the difference signal. |
| Ctrl + E | Export a mix, selection, track, group or active return. Choose among 23 encoding presets and enable verification. |
| F10 | Queue renders with saved settings and run up to four jobs in parallel. |
| F4 | Sequence an album, adjust gaps and overlaps, add artwork and identifiers, then export a continuous master, CUE sheet or individual files. |

The spectrum and sonogram support frequency inspection, a frozen view and comparisons between positions. Local Demucs separation can produce two, four or six stems. It is an optional processor that needs additional memory and the supplied model.

## Keep a session portable

Save a named version with **Ctrl + Alt + H** before major changes. Opening a previous version creates an unsaved copy. By default the editor retains ten earlier saves. Versions store references to the audio. Use **Ctrl + Alt + O** to locate moved files. Collect a copy with media before transferring a project. Plug-in binaries and licenses stay on their original system. Exchange rendered stems or standard MIDI with other studios. MasterLab does not read FLP or ALS sessions.

## Work from a script

Press **Ctrl + Shift + Y** to choose read, edit or file access for the current project. Live control is off by default. Review a proposal against the original and the difference signal. The separate `MasterLabCtl` client also reads saved projects offline. Run `MasterLabCtl describe` for the available actions and operations. The [command manual](../assets/Control-EN.html) includes JSON examples and MCP configuration.

## Design and engineering references

These sources informed the workflow and implementation. They describe their own products and standards. See [verification](TESTS.md) for what has been tested in MasterLab.

<details>
<summary>Arrangement, recording and navigation</summary>

- [Live concepts](https://www.ableton.com/en/live-manual/12/live-concepts/)
- [Arrangement View](https://www.ableton.com/en/live-manual/12/arrangement-view/)
- [Recording clips](https://www.ableton.com/en/live-manual/12/recording-new-clips/)
- [Comping](https://www.ableton.com/en/live-manual/12/comping/)
- [Launching clips](https://www.ableton.com/en/live-manual/12/launching-clips/)
- [Tempo and warping](https://www.ableton.com/en/live-manual/12/audio-clips-tempo-and-warping/)
- [Editing MIDI](https://www.ableton.com/en/live-manual/12/editing-midi/)
- [Capture MIDI](https://help.ableton.com/hc/en-us/articles/360000776450-Capture-MIDI)
- [Scene transitions](https://help.ableton.com/hc/en-us/articles/360019101360-Updates-to-Follow-Actions-in-Live-11)
- [Live arrangement edits](https://www.ableton.com/en/live-manual/12/arrangement-view/)
- [FL Studio crossfades](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_audioclip.htm)
- [Zero crossings](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm)
- [Live 12 linked tracks](https://www.ableton.com/en/live-manual/12/arrangement-view/#linked-track-editing)
- [Ableton Capture MIDI](https://help.ableton.com/hc/en-us/articles/360000776450-Capture-MIDI)
- [FL Studio note log](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/recording_scores.htm)
- [Edison recording modes](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Edison_5.htm)
- [Live arrangement navigation](https://www.ableton.com/en/live-manual/12/arrangement-view/)
- [Live backup sets](https://help.ableton.com/hc/en-us/articles/360000377870-Backup-Sets)

</details>

<details>
<summary>AutoMix</summary>

- [djay AutoMix](https://help.algoriddim.com/user-manual/djay-pro-windows/mixing/automix/using-automix)
- [VirtualDJ Automix Editor](https://virtualdj.com/manuals/virtualdj/editors/automixeditor.html)
- [djay cue selection](https://help.algoriddim.com/user-manual/djay-pro-windows/mixing/automix)
- [VirtualDJ pair editing](https://virtualdj.com/manuals/virtualdj/editors/automixeditor.html)

</details>

<details>
<summary>MIDI, patterns and sampling</summary>

- [FL Studio Channel Rack](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/channelrack.htm)
- [Live synchronization](https://www.ableton.com/en/manual/synchronizing-with-link-tempo-follower-and-midi/)
- [MIDI 1.0 summary](https://midi.org/summary-of-midi-1-0-messages)
- [WinMM short messages](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-midioutshortmsg)
- [ALSA Sequencer events](https://www.alsa-project.org/alsa-doc/alsa-lib/group___seq_event.html)
- [CoreMIDI packets](https://developer.apple.com/documentation/coremidi/midipacketlistinit(_:)
- [Note properties](https://www.ableton.com/en/live-manual/12/editing-midi/)
- [MPE in Live 12](https://www.ableton.com/en/live-manual/12/editing-mpe/)
- [MIDI Association](https://midi.org/wp-content/uploads/2025/04/CCRMA-OH24-presentation.pdf)
- [Steinberg Note Expression](https://steinbergmedia.github.io/vst3_doc/vstinterfaces/structSteinberg_1_1Vst_1_1NoteExpressionValueEvent.html)
- [FL Studio Channel Rack and steps](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/channelrack.htm)
- [Playlist variations](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm)
- [Live MIDI editing](https://www.ableton.com/en/live-manual/12/editing-midi/)
- [Live Sampler](https://www.ableton.com/en/live-manual/12/live-instrument-reference/)
- [SFZ grouping](https://sfzformat.com/headers/global/)
- [SFZ round robin](https://sfzformat.com/opcodes/seq_position/)
- [SFZ triggers](https://sfzformat.com/opcodes/trigger/)
- [SFZ loop end](https://sfzformat.com/opcodes/loop_end/)
- [SFZ playback modes](https://sfzformat.com/opcodes/loop_mode/)

</details>

<details>
<summary>Session files and formats</summary>

- [IFPI](https://isrc.ifpi.org/isrc-standard/isrc-structure)
- [FFmpeg](https://ffmpeg.org/ffmpeg-formats.html)
- [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch)
- [HTDemucs ONNX export](https://huggingface.co/StemSplitio/htdemucs-6s-onnx)
- [FLAC Picture](https://www.rfc-editor.org/rfc/rfc9639.html#name-picture)
- [ID3 APIC](https://id3.org/id3v2.3.0)
- [VorbisComment](https://wiki.xiph.org/VorbisComment)
- [FFmpeg cover art](https://ffmpeg.org/ffmpeg.html)
- [Live browser collections](https://www.ableton.com/en/live-manual/12/working-with-the-browser/)
- [Managing files and sets](https://www.ableton.com/en/live-manual/12/managing-files-and-sets/)
- [RF64](https://tech.ebu.ch/docs/tech/tech3306v1_1.pdf)
- [Live file management](https://www.ableton.com/en/live-manual/12/managing-files-and-sets/)
- [Collect All and Save](https://help.ableton.com/hc/en-us/articles/209775645-Collect-All-and-Save)
- [FL Studio file management](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/app_files.htm)

</details>

<details>
<summary>Mixing, devices and routing</summary>

- [Mixing](https://www.ableton.com/en/live-manual/12/mixing/)
- [Managing CPU load](https://www.ableton.com/en/live-manual/12/computer-audio-resources-and-strategies/)
- [Instrument, Drum and Effect Racks](https://www.ableton.com/en/live-manual/12/instrument-drum-and-effect-racks/)
- [Live audio effects](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/)
- [YIN](https://pubmed.ncbi.nlm.nih.gov/12002874/)
- [Ableton reference](https://www.ableton.com/en/live-manual/12/converting-audio-to-midi/)
- [Live track load and delay](https://www.ableton.com/en/live-manual/12/mixing/)
- [Live routing](https://www.ableton.com/en/live-manual/12/routing-and-i-o/)
- [Live chains and selector zones](https://www.ableton.com/en/live-manual/12/instrument-drum-and-effect-racks/)
- [Live sends](https://www.ableton.com/en/live-manual/12/mixing/)
- [FL Studio mixer](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer.htm)
- [Waves Vocal Rider](https://www.waves.com/riding-vocals-with-vocal-rider)
- [RX leveling](https://downloads.izotope.com/docs/rx6/45-leveler/index.html)
- [Live mixer levels](https://www.ableton.com/en/live-manual/12/mixing/)
- [Mix Assistant focus](https://support.izotope.com/hc/en-us/articles/47669834098957-Neutron-3-Mix-Assistant-FAQ)

</details>

<details>
<summary>Automation, tempo and mapping</summary>

- [Max for Live devices](https://www.ableton.com/en/live-manual/12/max-for-live-devices/)
- [Automation and modulation](https://help.ableton.com/hc/en-us/articles/209070629-Working-with-Automation-and-Modulation)
- [Clip envelopes](https://www.ableton.com/en/manual/clip-envelopes/)
- [Tempo automation](https://www.ableton.com/en/manual/automation/)
- [Warping to a grid](https://www.ableton.com/en/live-manual/12/audio-clips-tempo-and-warping/)
- [Time signature changes](https://www.ableton.com/en/live-manual/12/arrangement-view/)
- [Envelope lengths](https://www.ableton.com/en/live-manual/12/clip-envelopes/)
- [Live MIDI and key mappings](https://www.ableton.com/en/live-manual/12/midi-and-key-remote-control/)
- [FL Studio controller links](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/automation_linking.htm)
- [Pickup mode](https://www.image-line.com/fl-studio-learning-content/fl-studio-online-manual/html/envsettings_midi.htm)
- [Live automation recording](https://www.ableton.com/en/live-manual/12/automation-and-editing-envelopes/)
- [Logic Pro automation modes](https://support.apple.com/guide/logicpro/choose-automation-modes-lgcpb1a6ab26/mac)
- [VST3 editor notifications](https://steinbergmedia.github.io/vst3_doc/vstinterfaces/classSteinberg_1_1Vst_1_1IComponentHandler.html)

</details>

<details>
<summary>Audio interfaces and plug-ins</summary>

- [Steinberg](https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Persistence.html)
- [SDL audio streams](https://wiki.libsdl.org/SDL3/SDL_GetAudioStreamFormat)
- [SDL audio channels](https://wiki.libsdl.org/SDL3/SDL_AudioSpec)
- [cwASIO headers](https://github.com/s13n/cwASIO)
- [PortAudio formats](https://github.com/PortAudio/portaudio/blob/master/src/hostapi/asio/pa_asio.cpp)
- [Recording compensation](https://help.ableton.com/hc/en-us/articles/360010545559-How-Latency-Works)
- [Loopback timing](https://help.ableton.com/hc/en-us/articles/115000234830-Driver-Error-Compensation-FAQ)
- [FL Studio plug-in manager](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/envsettings_files.htm)
- [Live plug-in rescans](https://help.ableton.com/hc/en-us/articles/16261934134940-Rescanning-plug-ins-in-Live-12-1)
- [VSTPRESET layout](https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical%2BDocumentation/Locations%2BFormat/Preset%2BFormat.html)
- [Steinberg identifiers](https://github.com/steinbergmedia/vst3_pluginterfaces/blob/master/base/funknown.cpp)
- [JUCE implementation](https://github.com/juce-framework/JUCE/blob/7.0.12/modules/juce_audio_processors/format_types/juce_VSTPluginFormat.cpp)

</details>

<details>
<summary>Measuring, processing and mastering</summary>

- [WaveLab](https://www.steinberg.help/r/wavelab-pro/13.0/en/wavelab/topics/audio_montage/loudness_meta_normalizer_c.html)
- [Ozone Match EQ](https://izotope.com/community/blog/how-to-use-match-eq-in-ozone-9)
- [ITU-R BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I%21%21PDF-E.pdf)
- [EBU Tech 3342](https://tech.ebu.ch/docs/tech/tech3342.pdf)
- [Ozone Master Assistant](https://izotope.com/community/blog/how-to-use-master-assistant-in-ozone)
- [WaveLab profile comparison](https://www.steinberg.help/r/wavelab-pro/13.0/en/wavelab/topics/audio_analysis/comparing_loudness_profiles_t.html)
- [FabFilter spectral dynamics](https://www.fabfilter.com/help/pro-q/using/spectral-dynamics)
- [iZotope unmasking](https://izotope.com/community/blog/unmasking-your-mix-with-neutron)
- [Live spectral processing](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/)
- [Live limiter](https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/)
- [Pro-L 2 channel linking](https://www.fabfilter.com/help/pro-l/using/advancedsettings)
- [Ozone Maximizer](https://downloads.izotope.com/docs/ozone802/en/maximizer/index.html)
- [Apple Digital Masters AAC check](https://www.apple.com/apple-music/apple-digital-masters/)
- [Lossy codec overshoots](https://www.izotope.com/community/blog/avoid-artifacts-with-clip-free-compression-in-rx-7)
- [iZotope Insight Sound Field](https://help.izotope.com/docs/izotope-insight-help.pdf#page=28)
- [Steinberg SuperVision](https://www.steinberg.help/r/cubase-pro/cubaseplugref/15.0/en/_shared/topics/plug_ref/supervision/supervision_modules_phase_category_r.html)
- [FabFilter Pro-Q Spectrum Grab](https://www.fabfilter.com/help/pro-q/using/spectrumgrab)

</details>

<details>
<summary>Local control</summary>

- [Local control manual](../assets/Control-EN.html)
- [MCP protocol revision](https://modelcontextprotocol.io/specification/2026-07-28/basic/versioning)
- [MCP stdio transport](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports)
- [MCP server discovery](https://modelcontextprotocol.io/specification/2026-07-28/server/discover)
- [MCP tools](https://modelcontextprotocol.io/specification/2026-07-28/server/tools)
- [Windows named pipes](https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-security-and-access-rights)
- [Unix domain sockets](https://man7.org/linux/man-pages/man7/unix.7.html)

</details>
