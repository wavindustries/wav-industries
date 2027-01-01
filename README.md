# Gloss Comp
by .wav industries
A 3630-inspired compressor (VST3 + standalone). Unofficial; a by-ear style approximation, not a circuit model.

## Build without installing anything
1. Push changes to the gloss-comp branch.
2. Open Actions > Build Windows VST3, open the latest run on gloss-comp and wait for it to finish.
3. Download GlossComp-VST3 and copy "Gloss Comp.vst3" to C:\Program Files\Common Files\VST3
4. Rescan plugins in your DAW.

## Build locally (Visual Studio 2022 with C++, CMake, Git)
    cmake -B build -A x64
    cmake --build build --config Release

## French house pumping
Route the kick to the plugin's sidechain, turn on Sidechain. Start: threshold -28, ratio 8, attack 2 ms, release 180 ms.

Icons are CC BY 3.0: keep ICON-CREDITS.txt and the credit line in the window.

JUCE has its own license (AGPLv3 or commercial); check it before distributing.
