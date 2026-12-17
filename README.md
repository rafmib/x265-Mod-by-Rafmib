<p align="center"><img src="doc/banner.svg" alt="x265 Mod by Rafmib: x265 on steroids, 20 to 27 % faster, bit-identical output. Based on x265 Patman's mod." width="100%"></p>

A faster build of the x265 HEVC encoder, based on [x265 Mod by Patman](https://github.com/Patman86/x265-Mod-by-Patman). It keeps all of Patman's features and **produces the same output, faster**. Your usual settings still apply: no preset, CRF or VBV change is needed.

## What it brings

- **20 to 27 % faster than x265 Patman on Windows** (17 to 21 % less encoding time), **and about 15 % faster on Apple silicon** (13.4 % less). Measured on a Ryzen 9 9950X3D in 1080p and 4K, SDR and HDR, preset slow, CRF 18: 17 % less time on 48-frame clips, 21 % on 512-frame sequences. On an Apple M1 Pro, against x265 Patman built with the same compiler.
- **Byte-identical output**: on the validation clips, every HEVC stream has the same SHA-256 as x265 Patman's (compared with `--no-info`).
- **Faster motion search**:
  - SEA tables built only when successive elimination needs them;
  - candidates rejected on motion-vector cost before any interpolation;
  - one reused scratch buffer per sub-pixel search, SAD/SATD bounded by the current best cost, and no re-evaluation of positions already tested.
- **Faster picture input**: luma statistics computed while the frame is copied.
- **Less contention between threads**: shared atomic flags and counters are read with plain loads instead of read-modify-write instructions.
- **More NEON on Apple silicon**: a NEON `psyRdoQuantAll`, bit-exact with the C code, and the upstream NEON quant saturation fix. Built without `-ffast-math`, so the output is identical to the Windows builds.
- **An optimised build**: Clang with PGO (profile-guided optimisation, trained on real SDR and HDR encodes) and tuned for the target CPU.
- **8, 10 and 12 bits in a single executable**. Output stays 10-bit by default; use `--output-depth 8` or `--output-depth 12` to change it.
- **AviSynth and VapourSynth readers**, as in Patman's mod.
- **Crash report**: if x265 crashes, it writes what happened (error, frames encoded so far, version, stack) to stderr and to the `--log-file`, or else to `<input>.crash.log` next to the source. On Windows it also writes a minidump (`.crash.dmp`) for debugging. Nothing is sent anywhere. The `.crash.log` holds the full command line, so check its paths before you attach it to a public report, and share the `.crash.dmp` only with someone you trust.

The speed-up comes from both the code changes and the build. Identity checks were run on short clips: with VBV, a long encode may show small differences.

## Download

Release [x265-4.3+22+73+27+3-79fe2f91d-[Mod-by-Rafmib]](https://github.com/rafmib/x265-Mod-by-Rafmib/releases/tag/4.3%2B22%2B73%2B27%2B3-79fe2f91d). Windows and macOS builds come from the same commit.

| Archive | Platform |
|---|---|
| `x265-4.3+22+73+27+3-79fe2f91d-.Mod-by-Rafmib.-x64-znver5-clang22.1.8.zip` | Windows, AMD Ryzen 9000 (Zen 5) |
| `x265-4.3+22+73+27+3-79fe2f91d-.Mod-by-Rafmib.-x64-znver4-clang22.1.8.zip` | Windows, AMD Ryzen 7000 (Zen 4) |
| `x265-4.3+22+73+27+3-79fe2f91d-.Mod-by-Rafmib.-x64-x86-64-v3-clang22.1.8.zip` | Windows, AVX2 CPUs: Intel Haswell (2013) and later, AMD Zen 1 and later |
| `x265-4.3+22+73+27+3-79fe2f91d-.Mod-by-Rafmib.-x64-x86-64-clang22.1.8.zip` | Windows, any x86-64 CPU |
| `x265-4.3+22+73+27+3-79fe2f91d-.Mod-by-Rafmib.-macos-arm64-apple-m1-clang21.0.0.zip` | macOS 14+, Apple silicon (M1 and later) |

Each archive includes a `README.md` with usage examples and a `validation.json` with the checks. The release also holds the sources and PGO profiles (`-sources.zip` for Windows, `-macos-sources.zip` for macOS) and a `SHA256SUMS.txt`. The Windows builds were tested on a Ryzen 9 9950X3D only (the Zen 4, x86-64-v3 and Universal builds have not yet been tried on their own hardware), the macOS build on an Apple M1 Pro.

A downloaded macOS binary is quarantined by Gatekeeper: run `xattr -d com.apple.quarantine ./x265` once.

Versions follow Patman's notation: `4.3+22+73` is Patman's release, `+27` the upstream x265 commits added since (26, plus the NEON quant fix), `+3` Patman's commits, then the hash of the commit the builds were made from. `x265 --version` shows the same string followed by `[Mod by Rafmib]`, and the release tag points to that commit.

## License

[x265](https://www.videolan.org/developers/x265.html) is free software under the [GNU GPL v2](http://www.gnu.org/licenses/gpl-2.0.html). This mod is distributed under the same license.
