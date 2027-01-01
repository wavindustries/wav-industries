# Tingle

An ASMR finder, sampler and granular synth by **.wav industries**. VST3, AU (Mac) and standalone.

## Get the plugin

**Windows, without installing developer tools:** the `tingle` workflow builds it on every change. Open the repository's Actions tab, choose the latest `tingle` run, and download `Tingle-Windows`.

**On your own computer** (from this folder, with CMake 3.22+ and Xcode, or Visual Studio 2022 with C++):

    cmake -B build
    cmake --build build --config Release

Windows also needs the WebView2 package first: `nuget install Microsoft.Web.WebView2 -OutputDirectory packages`, then add `-DJUCE_WEBVIEW2_PACKAGE_LOCATION=<full path to packages>` to the first command.

Copy the result from `build/Tingle_artefacts/Release`:

| | VST3 | AU |
|---|---|---|
| Mac | `~/Library/Audio/Plug-Ins/VST3` | `~/Library/Audio/Plug-Ins/Components` |
| Windows | `C:\Program Files\Common Files\VST3` | |

The Mac build isn't notarised. If macOS blocks a downloaded copy, run `xattr -dr com.apple.quarantine` on the plugin.

## Use it

1. **Random ASMR** opens a YouTube search for a random ASMR sound. With an API key, it goes straight to a random video.
2. Play the video and press **Record**. Press **Stop**, or let it stop at 60 seconds. Silence at each end is trimmed.
3. Play some keys. **Sampler** plays the recording like a normal sampler, **Grains** breaks it into a texture.
4. Drag the edges of the waveform to choose a section. In Grains, click inside it to move the position.

Recordings are saved inside your DAW project. **Export WAV** saves one as a file. You can also drop in audio files.

### One-click random videos

Create a free key in Google Cloud: enable *YouTube Data API v3*, create an API key, then press **Add API key**. Google allows 100 searches a day by default, and Tingle gets about a dozen videos from each. The key is stored unencrypted in your user settings folder and never in a project.

### Recording computer audio

- **Mac:** needs macOS 13 or later. Allow your DAW under System Settings > Privacy & Security > Screen & System Audio Recording, then restart it. This records everything the Mac plays, so stop your DAW's playback first.
- **Windows:** on Windows 10 version 2004 or later, only Tingle's own browser is recorded. Older versions record everything that's playing.
- **Linux:** needs PulseAudio or PipeWire, and records everything that's playing.

If that isn't available, choose **Plugin input** and route audio to Tingle's side-chain input.

## Before you release it

- **Copyright:** most ASMR videos are all rights reserved. *Creative Commons only* is on by default, and those videos need credit. With an API key, Tingle keeps the title, channel and link with each recording.
- **YouTube:** its API policies don't allow apps to store copies of its videos or separate their audio, or to help others do so. Recording YouTube with a plugin you distribute puts that API access at risk. Get advice before selling it.
- **JUCE:** free under AGPLv3, which means publishing your source. Closed-source releases need a JUCE licence.
- **Font:** IBM Plex Sans Condensed, SIL Open Font License (`Assets/IBM-Plex-OFL.txt`).

## Tests

    cmake -B build -DTINGLE_TESTS=ON && cmake --build build --config Release --target TingleTests
