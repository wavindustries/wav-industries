# MR2 FX
Runs the 26 SP-303 effects as a VST3 / AU / standalone, using **your own copy** of the SP-303 v1.02 update.
This project contains no Roland code or data.

## Build
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release --parallel
Output is in `build/MR2FX_artefacts/Release`. CMake downloads JUCE 8.0.6.
No compiler? Push this folder to a GitHub repository: the included workflow builds Mac and Windows versions and
attaches them to the run under "Artifacts". Builds are unsigned.

## Use
Open the plugin, click **Load firmware...** and pick the update `.zip` (or any one of its `.mid` files). It is remembered.
Delay and Slicer follow the host tempo.

Command line: `sp303render <folder with .mid files> <effect 0-25> <k1> <k2> <k3> in.f32 out.f32`
(stereo float32 at 44.1 kHz). Run it with only the folder to list the effects.

## Layout
- `core/Firmware` rebuilds and verifies the flash image
- `core/V850` small CPU interpreter for the knob-mapping functions
- `core/Mr2` the effects DSP
- `core/Engine` ties them together
- `plugin/` JUCE wrapper, `docs/MR2_DSP.md` what was learned and how sure it is

## Licences
JUCE is AGPLv3 or commercial. Do not distribute Roland's firmware with builds, and avoid BOSS, Roland or
SP-303 in a product name. Get legal advice before selling this.
