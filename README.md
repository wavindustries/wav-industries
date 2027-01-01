# MR2 FX
Runs the 26 SP-303 effects, the 29 effects of the original SP-404, 82 effects of the SP-606 and 83 SP-808 effect patches as a
VST3 / AU / standalone, using **your own copies** of the SP-303 v1.02, SP-404 v1.04, SP-606 v1.09 and SP-808 v1.050 updates. Any one works alone.
This project contains no Roland code or data.

## Build
    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release --parallel
Output is in `build/MR2FX_artefacts/Release`. CMake downloads JUCE 8.0.6.
No compiler? Push this folder to a GitHub repository: the included workflow builds Mac and Windows versions and
attaches them to the run under "Artifacts". Builds are unsigned.

## Use
Open the plugin, click **Load firmware...** and pick the update `.zip` (or one of its `.mid` / `.bin` files). It is remembered.
Each machine has its own slot; switch with the **303 / 404 / 606 / 808** menu (automation: "Machine", "404 Mode" and "606 Mode"). The 303 and 404 share the three knobs. 808 patches have up to six knobs, the controls the patch assigns. 606 effects have up to 28, six to a page; 37 of them are hidden in the machine and have a submenu.
The Delay and Slicer of the 303 and 404, the 404's BPM Looper, and any 808 patch with Tempo Sync on, follow the host tempo. The 606's tempo effects also lock to the song position.

Command line: `sp303render <folder with .mid files> <effect 0-25> <k1> <k2> <k3> in.f32 out.f32`
(stereo float32 at 44.1 kHz). Run it with only the folder to list the effects.

## Layout
- `core/Firmware` rebuilds and verifies the flash image
- `core/V850` small CPU interpreter for the knob-mapping functions
- `core/Mr2` the effects DSP
- `core/Engine` ties them together
- `core/Sp808`, `core/H8s`, `core/Esp2` the same for the SP-808: loader and engine, CPU, DSP
- `core/Sp404`, `core/Mr3` the same for the SP-404 (its CPU is the SP-303's)
- `core/Sp606` the same for the SP-606, on the SP-303's CPU and the SP-808's DSP
- `plugin/` JUCE wrapper, `docs/MR2_DSP.md`, `docs/SP404.md`, `docs/SP606.md` and `docs/SP808.md` what was learned and how sure it is

## Licences
JUCE is AGPLv3 or commercial. Do not distribute Roland's firmware with builds, and avoid BOSS, Roland, SP-303, SP-404,
SP-606 or SP-808 in a product name. Get legal advice before selling this.
