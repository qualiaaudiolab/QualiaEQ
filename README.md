# QualiaEQ

An equaliser plugin (VST3, Windows) that applies equalisation curves defined by **time constants**:
CD/DAT emphasis, FM, RIAA, pre-RIAA phono, 78 rpm, reel-to-reel tape and cassette standards, or your own.
The curves are realised as minimum-phase FIR filters that match the exact analog transfer function to
better than **0.001 dB** from 20 Hz to 20 kHz at every supported sample rate.

By Qualia Audio Lab.

---

## Time constants in one paragraph

A time constant (τ, in µs) is another way to write a corner frequency:

**f = 1 / (2π·τ)**, or as a shortcut, **f (Hz) ≈ 159155 / τ (µs)**

| τ | f | τ | f |
|---|---|---|---|
| 3180 µs | 50 Hz | 70 µs | 2274 Hz |
| 318 µs | 500 Hz | 50 µs | 3183 Hz |
| 120 µs | 1326 Hz | 35 µs | 4547 Hz |
| 75 µs | 2122 Hz | 15 µs | 10610 Hz |

Each time constant is a corner where a 6 dB/octave slope starts or stops, 3 dB off the straight-line
asymptote. The standards use τ because they were originally specified as R·C values in analog networks.
In the plugin, hover over the graph to read any frequency as a time constant, and the reverse.

## How to use it

Two selectors define the correction:

- **Signal already decoded / played back with**: the playback EQ already in the signal chain.
  Choose *Flat* for a raw transfer, for example an emphasised CD rip or a flat phono preamp.
- **Correct playback curve**: the curve the source was actually recorded with.

The plugin applies *Correct ÷ Already-applied*. Examples:

| Task | Already decoded with | Correct curve |
|---|---|---|
| De-emphasise an emphasised CD/DAT rip | Flat | CD / DAT emphasis 50/15 µs |
| Apply CD pre-emphasis (encode) | CD / DAT emphasis 50/15 µs | Flat |
| 78 transferred through an RIAA preamp | RIAA (1954) | e.g. Columbia 78 (300N-16) |
| Flat phono preamp → RIAA | Flat | RIAA (1954) |
| NAB 15 ips tape played back with IEC EQ | IEC1 / CCIR 15 ips | NAB / IEC2 15 ips |

**SWAP** exchanges the two selectors (decode ↔ encode). The green summary line states the net operation in words.

**Custom curve**: up to 8 sections, each entered as µs *or* Hz (the other field updates automatically):

- *Rise*: +6 dB/oct above f (a zero)
- *Fall*: −6 dB/oct above f (a pole)
- *No shelf*: bass keeps rising below f with no shelf ("N" turnover of pre-RIAA curves)
- *Bass cut*: −6 dB/oct below f

Reference: 0 dB at DC (emphasis-type curves) or 0 dB at 1 kHz (phono/tape convention).

### Channel modes

Stereo · Mono (L+R summed, processed, sent to both outputs) · Mid · Side · Left · Right.
In the Mid, Side, Left and Right modes the unprocessed component is delayed to match the plugin latency,
so the M/S or L/R reconstruction is sample-exact.

### Infrasonic limit

Curves with a bass rise that never levels off (pre-RIAA "N" curves, or undoing a NAB bass cut) have
infinite gain at DC in theory. A Butterworth high-pass at the *Infrasonic limit* frequency (default 6 Hz)
bounds them. The curve stays exact to within 0.001 dB from about 3× that frequency upwards; the error
trace shows the deviation below 20 Hz. For curves that don't need it, the control is disabled.

### Display

- Green solid line: the realised FIR. Dashed line: the exact analog curve.
- Pills at the top: each corner as τ and frequency.
- Lower strip: realised − exact error in dB, with the worst case from 20 Hz to 20 kHz.
- FFT analyser behind the curves (ANALYSER menu): input/output, FFT size 2048–32768, averaging,
  slope tilt, range, freeze.
- LIGHT / DARK switches the theme. The choice is remembered for all instances.

## Standalone app: file playback and offline processing

The standalone `QualiaEQ.exe` does real-time processing like the plugin (live input, ASIO), and adds a
**FILE** panel:

- **Open** (or drop) a WAV / AIFF / FLAC file of any sample rate and resolution. The panel shows the
  format, length and, if it differs from the audio device, that playback is resampled for monitoring.
- **Transport**: back to start (Home), play / pause (Space), stop, loop, and a clock to the millisecond.
  The waveform takes a click or drag to locate. The mouse wheel zooms, Shift+wheel scrolls, **FIT** shows the
  whole file and **FOLLOW** keeps the playhead in view. **LIVE IN / FILE** chooses what is played through the filter.
- **LISTEN ST / L / R** (keys L and R): monitor one channel on both speakers, e.g. track 1 or track 3 of a
  4-track consumer tape. This is for monitoring only: processing, meters, analyser and processed files stay stereo.
- **Process file** (Ctrl+Enter) renders the whole file offline with the current settings: curves, custom
  curve, infrasonic limit, channel mode and gain. It runs at the file's **own** sample rate, the output keeps
  the source length exactly (latency removed) and the original is never modified.
  - Output resolution: same as source, 16-bit, 24-bit (TPDF dither for integer formats) or 32-bit float.
    The status line reports the peak level and any clipped samples.
  - BWF metadata of the source is always kept. With **BWF history** ticked (default), the processing is appended
    as a new BWF coding-history line, e.g.
    `A=PCM,F=96000,W=24,M=stereo,T=QualiaEQ 1.0.0-beta.3; decode CD / DAT emphasis 50/15 us; tau R15.00us F50.00us`
  - Naming: **prefix** or **suffix**, an optional free text (default `QEQ`), the operation and curves
    (`dec-CDemph5015`, `enc-RIAA`, `RIAA-to-Columbia78`, custom curves as `Custom-R15-F50`), and optionally the channel
    mode and gain. Example: `Track 01_QEQ_dec-CDemph5015.wav`. Existing files are never overwritten (`_2`, `_3`, ...
    are added).
  - The output goes to the source folder or a chosen folder (right-click the folder button to reset).

## Accuracy and latency

- Minimum-phase FIR whose magnitude equals the analog curve on the FFT grid from DC to Nyquist.
  Minimum phase is what the original RC networks produce, so there is no pre-ringing.
- Zeros at DC are realised exactly as digital high-pass sections, which keeps the design numerically exact
  even at 192/384 kHz.
- FIR length is chosen automatically (discarded tail energy below −120 dB): 512–65536 taps at 44.1/48 kHz.
- Latency: 512 samples at 44.1/48 kHz, 1024 at 88.2/96 kHz, 2048 at 176.4/192 kHz (≈10.7 ms). It is
  reported to the host, and WaveLab compensates for it automatically.
- Changing the curve while audio is running crossfades to the new filter without clicks.

`qeq_verify` (built and run by CI) checks every curve, both directions, at 44.1/48/96/192 kHz.

## Install (Windows)

1. Download `QualiaEQ-Windows-x64.zip` from the Releases page and unzip it.
2. Copy the `QualiaEQ.vst3` folder to `C:\Program Files\Common Files\VST3\`.
3. In WaveLab: *Preferences → Plug-ins → Rescan*. QualiaEQ appears under the *Qualia Audio Lab* vendor
   (EQ category).

`QualiaEQ.exe` is a standalone version for quick tests without a host.

## Preset curves (playback time constants)

| Group | Curve | Time constants |
|---|---|---|
| Digital / FM | CD / DAT emphasis | 50 / 15 µs |
| | FM Europe / USA / Dolby FM | 50 µs / 75 µs / 25 µs |
| RIAA | RIAA (1954) | 3180 / 318 / 75 µs |
| | RIAA + Neumann | + 3.18 µs |
| | IEC RIAA (1976) | + 7950 µs rumble filter |
| Pre-RIAA LP / 45 | Columbia LP (500C-16) | 1590 / 318 / 100 µs |
| | NAB 1949 / Orthacoustic (500B-16) | 3180 / 318 / 100 µs |
| | NAB 1942 (500N-16) | — / 318 / 100 µs |
| | AES 1951 (400N-12) | — / 398 / 63.7 µs |
| | RCA Old Orthophonic (500N-13.7) | — / 318 / 75 µs |
| | RCA 45 (800N-13.7) | — / 200 / 75 µs |
| | Decca ffrr LP #1 / 78 (500N-0) | — / 318 / — |
| | Decca ffrr LP #2 (500N-10.5) | — / 318 / 50 µs |
| | London LP (500C-10.5) | 1590 / 318 / 50 µs |
| | Teldec (500R-11) | 3180 / 318 / 50 µs |
| 78 rpm | European 78 (250N-0) | — / 636.6 / — |
| | Blumlein 300 (300N-0) | — / 530.5 / — |
| | Columbia 78 (300N-16) | — / 530.5 / 100 µs |
| | Old RCA 78 (800N-8) | — / 199 / 36.7 µs |
| | Decca 78 ffrr (300N-5.5) | — / 530.5 / 25 µs |
| | CCIR 78 (350N-10.5) | — / 450 / 50 µs |
| | IEC N78 (350A-10.5) | 3180 / 450 / 50 µs |
| Tape | NAB / IEC2 15 & 7.5 ips | 3180 / 50 µs |
| | NAB / IEC2 3.75 ips | 3180 / 90 µs |
| | IEC1 / CCIR 15 ips | ∞ / 35 µs |
| | IEC1 / CCIR 7.5 ips | ∞ / 70 µs |
| | CCIR 7.5 ips pre-1966 | ∞ / 100 µs |
| | AES / IEC2 30 ips | ∞ / 17.5 µs |
| | NagraMaster 15 ips | 3180 / 13.5 µs |
| | DIN 3.75 ips (1962) | 3180 / 120 µs |
| | IEC 3.75 ips (1962–68) | 3180 / 140 µs |
| Cassette | Type I | 3180 / 120 µs |
| | Type II / IV | 3180 / 70 µs |

"—" = no shelf (bass rises without limit, bounded by the infrasonic limit). Tape curves are expressed
relative to flux-flat reproduction. Converting between two tape standards is therefore exact; the
absolute head/playback-amplifier response is not modelled.

Dolby NR (A/B/C/SR) is level-dependent companding and cannot be represented by fixed time constants.
Only the fixed 25 µs Dolby FM emphasis is included.

Phono curve values follow the IASA TC-04 equalisation tables, the Audacity "playback equalization for
78 rpm shellacs and early 33 LPs" tables and microgroove.jp. Tape values follow IASA TC-04 §5.4.10 and
richardhess.com (NagraMaster).

## Building

Requires CMake ≥ 3.22 and Visual Studio 2022 or newer (JUCE 8 is fetched automatically).

```
cmake -B build -A x64
cmake --build build --config Release --target QualiaEQ_VST3 QualiaEQ_Standalone qeq_verify
build\Release\qeq_verify.exe
```

Pushing a tag `v*` builds the Windows release zip with GitHub Actions and attaches it to a GitHub Release.

## Third-party

- JUCE 8 (AGPLv3 / commercial): https://juce.com
- pocketfft (BSD-3-Clause), `third_party/pocketfft`
- Inter typeface (SIL OFL 1.1), `resources/fonts`
