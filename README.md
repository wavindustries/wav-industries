# Gloss Comp
by .wav industries
A 3630-inspired compressor (VST3 + standalone, plus AU on Mac). Unofficial; a by-ear style approximation, not a circuit model.

## Build without installing anything
1. Push changes to the gloss-comp branch.
2. Open Actions > Build Gloss Comp, open the latest run on gloss-comp and wait for it to finish.
3. Download GlossComp-VST3 and copy "Gloss Comp.vst3" to C:\Program Files\Common Files\VST3
4. Rescan plugins in your DAW.

## Install on Mac
Download GlossComp-Mac from the run, then unzip until you see the plugins.
- Logic / GarageBand: copy "Gloss Comp.component" to ~/Library/Audio/Plug-Ins/Components
- Ableton, Reaper and others: copy "Gloss Comp.vst3" to ~/Library/Audio/Plug-Ins/VST3

The build is not notarized. If macOS blocks it, run this in Terminal for each copy you installed:

    xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Gloss Comp.component"

## Build locally (Visual Studio 2022 with C++, CMake, Git)
    cmake -B build -A x64
    cmake --build build --config Release

## French house pumping
Route the kick to the plugin's sidechain, turn on Sidechain. Start: threshold -28, ratio 8, attack 2 ms, release 180 ms.

Icons are CC BY 3.0: keep ICON-CREDITS.txt and the credit line in the window.

JUCE has its own license (AGPLv3 or commercial); check it before distributing.
