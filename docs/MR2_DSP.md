# How the SP-303 effects work (v1.02 update)

Everything here was derived from the update file. Names such as "R0" are mine, not Roland's.

## 1. The update file
Eight MIDI files, each one 64 KB block of SysEx (`41 dev 00 44 12 | 4-byte address | data | sum`).
Data is 7-bit packed: one byte of high bits, then seven data bytes, bit *i* belonging to byte *i*.
Flash base is `0x100000`. All eight 16-bit block sums match the `CHECK SUM = xxxx` text in the files.

## 2. Two processors
| Chip | Job |
|---|---|
| NEC V850E (uPD703101A) | panel, sequencer, samples, **knob-to-coefficient mapping** |
| Roland "MR2" DSP (TC203C040AF) | **all effect audio**; program loaded by the CPU |

The CPU's own boot ROM is not in the update. None of the effect code needs it.

## 3. Effect table, `0x10096C`, 20 bytes each
`parameter function, first word 0xDF, last word 0x1FC, DSP program, delay-RAM enable list`

MFX 1-21 are mapped to table entries by the bytes at `0x10CAF2`.

| Effect | Entry | Parameter code | DSP program |
|---|---|---|---|
| Filter+Drive | 0 | `1143E8` | `10100C` |
| Pitch | 1 | `1157F8` | `101490` |
| Delay | 3 | `1163B8` | `101D98` |
| Vinyl Sim | 4 | `1167E8` | `106A5C` |
| Isolator | 5 | `114AE0` | `10584C` |
| Reverb | 6 | `115BA8` | `1026A0` |
| Tape Echo | 14 | `114220` | `10221C` |
| Chorus | 13 | `113978` | `102B24` |
| Flanger | 7 | `1146DC` | `102FA8` |
| Phaser | 8 | `115438` | `10342C` |
| Tremolo/Pan | 17 | `116610` | `1038B0` |
| Distortion | 10 | `1140C8` | `103D34` |
| Overdrive | 11 | `1152E0` | `1041B8` |
| Fuzz | 12 | `114988` | `10463C` |
| Wah | 9 | `11707C` | `104AC0` |
| Octave | 25 | `11515C` | `107C6C` |
| Compressor | 16 | `113B5C` | `104F44` |
| Equalizer | 18 | `113884` | `1053C8` |
| Lo-Fi | 20 | `114D30` | `105CD0` |
| Noise Gen | 15 | `114E68` | `106154` |
| Radio Tuning | 19 | `1159B8` | `1065D8` |
| Slicer | 22 | `11610C` | `107364` |
| Ring Mod | 23 | `115D48` | `1077E8` |
| Chromatic PS | 2 | `113D18` | `101914` |
| Voice Trans | 24 | `116D84` | `1080F0` |
| Center Canceler | 21 | `116C44` | `106EE0` |

Parameter functions receive a message: 0 init, 1 start, 2 stop, 4 knob change, 6 restart, 7 timer.
Helpers: `118490` writes an 8-bit coefficient, `11841C` a 15-bit one, `113024` reads the three knobs, `1130A0` starts a timer.

## 4. MR2 DSP
384 instructions per 44.1 kHz sample (`0x80-0x1FF`; effects own `0xDF-0x1FC`), 24-bit data, two 30-bit accumulators
(A, B) with a three-instruction store delay, a 128-word internal ring that shifts one place per sample, and external delay RAM.

    bits 23-21 delay RAM | 20-17 opcode | 16-10 address | 9-8 shift | 7-0 coefficient

Shift 0-3 means >>7, >>6, >>5, >>3. Addresses 1-4 read the constants 0x10, 0x400, 0x10000, 0x400000.

| Op | Meaning |
|---|---|
| 0-7 | multiply-accumulate. bit 0 replace, bit 1 store saturated accumulator first, bit 2 use B |
| 8 | store A wrapped to 24 bits, then A = value (oscillator phases) |
| 9 / 10 | A = abs(m) / store A, then A = abs |
| 11 | multiply by a register: R0, R1 or R2; optional 1-x or negate; bit 6 selects the low half |
| 12 | store max(0, A), then A = value |
| 14 | A = sign(m) |
| 15 | special: low-half multiply, load R0/R1/R2, delay RAM latches, jumps, audio I/O |

**Compare** (op 11, transform 3): if the result is >= 0, instructions +2..+4 see zero operands, otherwise +5..+6 do.
**Jumps** have one delay slot. 01/11 jump if A/B >= 0, 02/12 if < 0, 00 always.
**Delay RAM**: a transfer takes six instructions: 2 mode bits + 16-bit address. Mode 1 read, 2 write, 3 modulated.
Immediate addresses count in **units of 4 samples**. The modulation register has 11 fractional bits, which also load R0 for interpolation.

## 5. How sure is each part?
Confirmed by independent evidence inside the firmware:
- **Opcodes, stores, abs**: the drive stage is exactly `1.5x` below 0.5 and `x(2-|x|)` above, continuous at 0.5 and flat at 1.
- **Compare**: Wah's piecewise-linear segments meet at the compare thresholds (0.5 and 0.10).
- **Jumps**: Lo-Fi compresses with slopes 1.6 / 0.4 and expands with 0.625 / 2.5, exact reciprocals.
- **Address unit of 4**: right-channel offsets agree in four effects (1024/4096, 2048/8192, 7168/28672, 8000/32000).

Reasonable but **not proven** without hardware:
- Effect names and knob labels. The update has no names for them; the MFX order comes from the table at `0x10CAF2`, the
  names from Roland's published SP-404 effect list, and the match from what each program does.
- Delay RAM word format. I used the 14+2-bit float documented for Roland's related ESP chip. Affects noise floor only.
- Op 13, used once, in Voice Trans. Treat Voice Trans as experimental.
- Input/output level staging and the codec. The system program around the effects (`0x10BD60`) is not emulated.
- Slow coefficient glides (`11834C`) jump straight to their end value.

## 6. Reading the algorithms
Filter+Drive: 24 dB/oct low-pass made of two cascaded state-variable filters, smoothed cutoff and resonance,
fixed EQ, soft clip evaluated at 2x rate, tone filter, level. Delay: stores at half rate with FIR filters both ways.
Vinyl Sim: look-ahead compressor, noise and crackle
generators, and a modulated delay for wow and flutter.
