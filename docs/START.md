[MasterLab Studio](../README.md) / Quick start

# Make a first mix

Open MasterLab and press **Ctrl + ,** for Preferences. The first launch is in English and full screen. Press **F11** to toggle the window or choose a startup view under **Graphics**. **Interface → Language** changes the language immediately. You can also use the **View** menu. Close the app normally to keep your choice.

## 1. Set up audio

Choose an output in **Preferences → Audio**. Start with a buffer of 512 samples. If playback stutters, try 1024, enable low power mode and use a 30 FPS limit. Lower the buffer if you need less delay when playing an instrument. Check **Ctrl + Shift + B** for processing time and device latency.

## 2. Add material

Drop audio or video onto a track. The local converter reads the first audio stream by default. To choose another stream, use the File menu. Press **Space** to play. Use **B** for the browser or **Ctrl + Shift + N** to start with a template.

| To work with | Start here |
| --- | --- |
| A recording | Choose an input with **Ctrl + R**, arm the track and press **F9**. Use **Ctrl + Shift + R** to select parts from different takes. |
| A MIDI instrument | Use **Ctrl + Shift + P** for the computer keyboard. **Z** and **X** change the octave while it is active. |
| Two finished tracks | Open AutoMix with **F12**. Compare the transition options for the pair, audition the overlap and apply the result to the arrangement. |
| A plug-in | Open **Preferences → VST plug-ins**, add its folder and scan it. Use **Ctrl + F** to find a device. Only scan plug-ins you trust. |

## 3. Check and export

Use **Ctrl + Shift + L** to open the mastering assistant. Compare variants at matched loudness. **F6** checks the full mix, **F7** recalls snapshots and **F8** previews the encoded result. Export with **Ctrl + E**.

Save a project with **Ctrl + S**. The project file references audio on disk. Collect a copy with media before moving to another machine. Save an audio render of any track that depends on a plug-in the other machine may lack.

## 4. Find your way back

Use **Ctrl + Alt + H** to open an earlier edit as a separate copy. If audio is missing, use **Ctrl + Alt + O** to locate files and preview replacements. Project history stores the edits and paths to the media. Keep a separate backup of the recordings.

Open **Help → User guide** for the illustrated manual, **F1** for shortcuts or **Ctrl + K** to find a command. The [feature guide](FEATURES.md) covers more workflows. The [build guide](BUILD.md) covers dependencies for developers.
