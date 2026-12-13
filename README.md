# x265 Mod by Rafmib

A faster build of the x265 HEVC encoder, based on [x265 Mod by Patman](https://github.com/Patman86/x265-Mod-by-Patman). It keeps all of Patman's features and **produces the same output, faster**. Your usual settings still apply: no preset, CRF or VBV change is needed.

## What it brings

- **About 16 to 21 % less encoding time** than x265 Patman. Measured on a Ryzen 9 9950X3D in 1080p and 4K, SDR and HDR, preset slow, CRF 18: 16.6 % saved on 48-frame clips and 21.3 % on 512-frame sequences.
- **Byte-identical output**: on the validation clips, every HEVC stream has the same SHA-256 as x265 Patman's (compared with `--no-info`).
- **Faster motion search**:
  - SEA tables built only when successive elimination needs them;
  - candidates rejected on motion-vector cost before any interpolation;
  - one reused scratch buffer per sub-pixel search, SAD/SATD bounded by the current best cost, and no re-evaluation of positions already tested.
- **Faster picture input**: luma statistics computed while the frame is copied.
- **An optimised build**: Clang with PGO (profile-guided optimisation, trained on real SDR and HDR encodes) and tuned for the target CPU.
- **8, 10 and 12 bits in a single executable**. Output stays 10-bit by default; use `--output-depth 8` or `--output-depth 12` to change it.
- **AviSynth and VapourSynth readers**, as in Patman's mod.

The speed-up comes from both the code changes and the build. Identity checks were run on short clips: with VBV, a long encode may show small differences.

## Download

Windows x64 executables are in the [Releases](https://github.com/rafmib/x265-Mod-by-Rafmib/releases):

| Archive | CPU |
|---|---|
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-znver5-clang22.1.8.zip` | AMD Ryzen 9000 (Zen 5) |
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-znver4-clang22.1.8.zip` | AMD Ryzen 7000 (Zen 4) |
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-x86-64-v3-clang22.1.8.zip` | AVX2 CPUs: Intel Haswell (2013) and later, AMD Zen 1 and later |
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-x86-64-clang22.1.8.zip` | any x86-64 CPU |

Each archive includes a `README.md` with usage examples and a `validation.json` with the checks. The `-sources.zip` archive holds the sources and PGO profiles of all four builds. Only the Ryzen 9 9950X3D has been tested; the Zen 4, x86-64-v3 and Universal builds have not yet been tried on their own hardware.

Versions follow Patman's notation: `4.3+22+73+26+3-97e68949d` is Patman's release `4.3+22+73`, followed by `+26+3` for the commits added since that release, and the base commit `97e68949d`. `x265 --version` shows the same string.

## License

[x265](https://www.videolan.org/developers/x265.html) is free software under the [GNU GPL v2](http://www.gnu.org/licenses/gpl-2.0.html). This mod is distributed under the same license.
