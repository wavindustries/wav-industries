# NOSUM 0.2

by .wav industries

A peg-sequencer toy synth (VST3, standalone, AU on macOS), modelled by ear and measurement on demo
recordings of a 1978 toy. 

## Build on your computer
Needs CMake 3.22+ and a C++ compiler (Visual Studio 2022 on Windows, Xcode on macOS).

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

The plugin lands in build/NOSUM_artefacts/Release/VST3. Copy NOSUM.vst3 to
C:\Program Files\Common Files\VST3 (Windows) or ~/Library/Audio/Plug-Ins/VST3 (macOS), then rescan.
Or put this folder in a GitHub repository: the included workflow builds Windows and macOS downloads.

## Use
- Mode: Off / Keys / Keys + Sequencer. It opens in Keys, so it does not drone when loaded.
- Click the grid to place a peg; click it again to leave a timed rest.
- MIDI middle C plays the lowest key. Only white keys C to E play unless Chromatic MIDI is on.

## Measured from the recordings
Lowest key about 525 Hz; step time about 30 to 680 ms; notes last the whole step; empty step is a rest.

## Estimates to check against a real unit
Pulse width (8%), speaker response (includes the recording microphones), pitch slider range,
volume step sizes, and that a held key interrupts the sequencer.

## Art
- Character: your model (freaktter.glb), pre-rendered to Assets/walker.png.
- Background: Whale Car Wash, Oklahoma City. John Margolies Roadside America Photograph Archive,
  Library of Congress (no known restrictions on publication).
