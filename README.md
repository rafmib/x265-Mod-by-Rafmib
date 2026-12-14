# x265 Mod by Rafmib

A faster build of the x265 HEVC encoder, based on [x265 Mod by Patman](https://github.com/Patman86/x265-Mod-by-Patman). It keeps all of Patman's features and **produces the same output, faster**. Your usual settings still apply: no preset, CRF or VBV change is needed.

## What it brings

- **About 16 to 21 % less encoding time** than x265 Patman on Windows, and about 7 to 8 % on Apple silicon. Measured on a Ryzen 9 9950X3D in 1080p and 4K, SDR and HDR, preset slow, CRF 18: 16.6 % saved on 48-frame clips and 21.3 % on 512-frame sequences.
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

Windows x64, release [x265-4.3+22+73+26+3-97e68949d-[Mod-by-Rafmib]](https://github.com/rafmib/x265-Mod-by-Rafmib/releases/tag/4.3%2B22%2B73%2B26%2B3):

| Archive | CPU |
|---|---|
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-znver5-clang22.1.8.zip` | AMD Ryzen 9000 (Zen 5) |
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-znver4-clang22.1.8.zip` | AMD Ryzen 7000 (Zen 4) |
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-x86-64-v3-clang22.1.8.zip` | AVX2 CPUs: Intel Haswell (2013) and later, AMD Zen 1 and later |
| `x265-4.3+22+73+26+3-97e68949d-.Mod-by-Rafmib.-x64-x86-64-clang22.1.8.zip` | any x86-64 CPU |

macOS on Apple silicon, release [x265-4.3+22+73+27+3-6c43acd36-[Mod-by-Rafmib]](https://github.com/rafmib/x265-Mod-by-Rafmib/releases/tag/4.3%2B22%2B73%2B27%2B3):

| Archive | CPU |
|---|---|
| `x265-4.3+22+73+27+3-6c43acd36-.Mod-by-Rafmib.-macos-arm64-apple-m1-clang21.0.0.zip` | Apple silicon (M1 and later), macOS 14+ |

Each archive includes a `README.md` with usage examples and a `validation.json` with the checks. Each release also holds a `-sources.zip` archive with the sources and PGO profiles of its builds, and a `SHA256SUMS.txt`. The Windows builds were tested on a Ryzen 9 9950X3D only (the Zen 4, x86-64-v3 and Universal builds have not yet been tried on their own hardware), the macOS build on an Apple M1 Pro.

The macOS build adds one upstream fix for the Arm NEON code (quant saturation), hence its version `4.3+22+73+27+3`. It is built without `-ffast-math`, so its output is byte-identical to the Windows builds. A downloaded binary is quarantined by Gatekeeper: run `xattr -d com.apple.quarantine ./x265` once.

Versions follow Patman's notation: `4.3+22+73` is Patman's release, followed by `+26+3` (`+27+3` on macOS) for the commits added since that release, and a commit hash. `x265 --version` shows the same string. The hash is the commit each build started from:

- Windows: `97e68949d`, Patman's commit on which the Rafmib changes (commit `3e4392539` here) were applied.
- macOS: `6c43acd36` of this repository, which holds the Rafmib changes and the upstream NEON fix, counted in `+27`. Its release tag points to that commit.

## License

[x265](https://www.videolan.org/developers/x265.html) is free software under the [GNU GPL v2](http://www.gnu.org/licenses/gpl-2.0.html). This mod is distributed under the same license.
