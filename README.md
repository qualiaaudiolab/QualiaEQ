# QualiaEQ

An equaliser plugin (VST3, Windows) that applies equalisation curves defined by **time constants**:
CD/DAT emphasis, FM, RIAA, pre-RIAA phono, 78 rpm, reel-to-reel tape and cassette standards, or your own.
The curves are realised as minimum-phase FIR filters that match the exact analog transfer function to
better than **0.001 dB** from 20 Hz to 20 kHz at every supported sample rate.

By Carlos Nascimento, Qualia Audio Lab. Free and open source (AGPLv3, see *Licence* below).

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
    `A=PCM,F=96000,W=24,M=stereo,T=QualiaEQ 1.0.0-rc.4; decode CD / DAT emphasis 50/15 us; tau R15.00us F50.00us`
  - Naming: **prefix** or **suffix**, an optional free text (default `QEQ`), the operation and curves
    (`dec-CDemph5015`, `enc-RIAA`, `RIAA-to-Columbia78`, custom curves as `Custom-R15-F50`), and optionally the channel
    mode and gain. Example: `Track 01_QEQ_dec-CDemph5015.wav`. Existing files are never overwritten (`_2`, `_3`, ...
    are added).
  - The output goes to the source folder or a chosen folder (right-click the folder button to reset).

### Line-up tones (TONES)

**TONES** scans the head of the loaded file (first 2, 5 or 10 minutes, or all of it) and lists what it finds,
with markers on the waveform. Click a row or a marker to locate there.

- Steady tones: frequency, nearest nominal frequency with the offset in %, sine level in dBFS per channel
  (a full-scale sine reads 0 dBFS), L-R phase and a confidence figure (signal-to-noise, duration and stability).
- Dolby tones, identified by their frequency-modulation pulses: A (850 Hz, a pulse every 750 ms),
  B (400 Hz, 500 ms), C (400 Hz, 1.1 s, and the double-pulse version used before 1982) and S (400 Hz, pulse pairs).
  Dolby SR noise is recognised by its 20 ms gaps every 2 s. Real Dolby modules drift, so the pulse period is
  matched within +-15 %; each channel can carry the tone of its own module.
- Sweeps and other broadband noise are marked but not used for the EQ fit.

The reference is the plain line-up tone nearest 1 kHz (then 400, 700 or 315 Hz); click **Ref** to choose another.
Dolby tones are shown for level only (they sit at Dolby level, not at reference level). Enter in **Should be** the
level each tone should have relative to the reference, as written on the box or on the test-tape sheet, or use
the 0 / -10 / -20 dB buttons. **Deviation** is measured minus expected.

The suggestions are ranked by the remaining rms error:

- every pair of library curves (replay EQ used, correct EQ), limited by curve family and tape speed. Pairs
  with the same response are listed once. With **Keep replay EQ** on, the replay EQ is taken from
  "Already decoded with" and only the correct curve is searched;
- a custom fit with time constants (an HF shelf and/or an LF shelf), when there are at least two tones in that band.

**APPLY** (or a double-click) sets the curves. Notes warn about HF losses steeper than any first-order EQ (usually
azimuth, head wear or contact), large L-R phase at HF, and an L/R level difference on the reference tone.
Line-up oscillators on recorders and desks were rarely precise, so a few % off nominal is normal: the offset is
shown for information and does not change the fit. Tape speed is not measured here.

## Meters and window

The meters show input and output in one of three modes, chosen under METER: sample peak (dBFS), RMS
(300 ms, AES17: a full-scale sine reads 0 dBFS) or VU (sine-calibrated, 99 % in 300 ms, 0 VU at a chosen
dBFS level, -18 by default). Click the meters to reset the hold values.
The window can be resized but not below the size where text would have to shrink or be cut. In the
standalone app the title bar has a maximise button, and a double-click on the title bar or on the
QualiaEQ header toggles full screen.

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
`qeq_tonetest` (also run by CI) checks the tone detection and EQ suggestions on synthetic tape headers.
Worst case at release: 0.00046 dB (20 Hz – 20 kHz), which is the infrasonic limit acting at 20 Hz.

## Install (Windows)

1. Download `QualiaEQ-Windows-x64.zip` from the Releases page and unzip it.
2. Copy the `QualiaEQ.vst3` folder to `C:\Program Files\Common Files\VST3\`.
3. In WaveLab: *Preferences → Plug-ins → Rescan*. QualiaEQ appears under the *Qualia Audio Lab* vendor
   (EQ category).

`QualiaEQ.exe` is a standalone version for quick tests without a host.

## Preset curves (playback equalisation)

| Group | Curve | Playback sections (time constants) | 0 dB at | Filename tag | Notes |
|---|---|---|---|---|---|
| Flat | Flat (no EQ) | — | DC | `Flat` | No equalisation. |
| Digital emphasis / FM | CD / DAT emphasis 50/15 us | rise 15 µs, fall 50 µs | DC | `CDemph5015` | Red Book / IEC 60908 and AES3/DAT emphasis. Playback = de-emphasis. |
| Digital emphasis / FM | FM 50 us (Europe) | fall 50 µs | DC | `FM50` | Broadcast FM de-emphasis. |
| Digital emphasis / FM | FM 75 us (USA / Japan) | fall 75 µs | DC | `FM75` | Broadcast FM de-emphasis. |
| Digital emphasis / FM | Dolby FM 25 us | fall 25 µs | DC | `DolbyFM25` | Fixed 25 us emphasis used with Dolby B FM. Does NOT decode Dolby B companding. |
| RIAA | RIAA (1954) | rise 318 µs, fall 3180 µs, fall 75 µs | 1 kHz | `RIAA` | 3180 / 318 / 75 us. |
| RIAA | RIAA + Neumann 3.18 us | rise 318 µs, fall 3180 µs, fall 75 µs, rise 3.18 µs | 1 kHz | `RIAA-Neumann` | RIAA with the cutting-amp 50 kHz pole compensated. |
| RIAA | IEC RIAA (1976, 7950 us) | rise 318 µs, fall 3180 µs, fall 75 µs, bass cut 7950 µs | 1 kHz | `RIAA-IEC` | RIAA with the IEC 60098 amendment 20 Hz rumble high-pass. |
| Pre-RIAA LP / 45 | Columbia LP (500C-16) | rise 318 µs, fall 1590 µs, fall 100 µs | 1 kHz | `ColumbiaLP` | 1948-1956. |
| Pre-RIAA LP / 45 | NAB 1949 / Orthacoustic (500B-16) | rise 318 µs, fall 3180 µs, fall 100 µs | 1 kHz | `NAB1949` | 1949-1958. |
| Pre-RIAA LP / 45 | NAB 1942 (500N-16) | no-shelf bass 318 µs, fall 100 µs | 1 kHz | `NAB1942` | 1942-1949. |
| Pre-RIAA LP / 45 | AES 1951 (400N-12) | no-shelf bass 397.9 µs, fall 63.66 µs | 1 kHz | `AES1951` | 1951-1958. |
| Pre-RIAA LP / 45 | RCA Old Orthophonic (500N-13.7) | no-shelf bass 318 µs, fall 75 µs | 1 kHz | `RCAoldOrtho` | 1947-1952. |
| Pre-RIAA LP / 45 | RCA 45 (800N-13.7) | no-shelf bass 200 µs, fall 75 µs | 1 kHz | `RCA45` | 1947-1952. |
| Pre-RIAA LP / 45 | Decca ffrr LP #1 / 78 (500N-0) | no-shelf bass 318 µs | 1 kHz | `ffrrLP1` | c.1950-1952; also many 78s. |
| Pre-RIAA LP / 45 | Decca ffrr LP #2 (500N-10.5) | no-shelf bass 318 µs, fall 50 µs | 1 kHz | `ffrrLP2` | c.1952-1957. |
| Pre-RIAA LP / 45 | London LP (500C-10.5) | rise 318 µs, fall 1590 µs, fall 50 µs | 1 kHz | `LondonLP` | 1949-1956. |
| Pre-RIAA LP / 45 | Teldec (500R-11) | rise 318 µs, fall 3180 µs, fall 50 µs | 1 kHz | `Teldec` | 1955-c.1962. |
| 78 rpm | European 78 (250N-0) | no-shelf bass 636.6 µs | 1 kHz | `Euro78` | 1926-1946. |
| 78 rpm | Blumlein 300 (300N-0) | no-shelf bass 530.5 µs | 1 kHz | `Blumlein300` | 1926-1946. |
| 78 rpm | Columbia 78 (300N-16) | no-shelf bass 530.5 µs, fall 100 µs | 1 kHz | `Columbia78` | 1938-1948. |
| 78 rpm | Old RCA 78 (800N-8) | no-shelf bass 199 µs, fall 36.7 µs | 1 kHz | `OldRCA78` | 1941-1947. |
| 78 rpm | Decca 78 ffrr (300N-5.5) | no-shelf bass 530.5 µs, fall 25 µs | 1 kHz | `Decca78` | 1944-1956. |
| 78 rpm | CCIR 78 (350N-10.5) | no-shelf bass 450 µs, fall 50 µs | 1 kHz | `CCIR78` | 1952-1955. |
| 78 rpm | IEC N78 (350A-10.5) | rise 450 µs, fall 3180 µs, fall 50 µs | 1 kHz | `IEC-N78` | 1955 onward. |
| Reel-to-reel tape | AES / IEC2 30 ips (17.5 us) | rise 17.5 µs | 1 kHz | `AES30ips` | 1981, current. |
| Reel-to-reel tape | CCIR / IEC1 30 ips (35 us) | rise 35 µs | 1 kHz | `CCIR30ips` | 1953-1966 / 1968. |
| Reel-to-reel tape | IEC1 / CCIR 15 ips (35 us) | rise 35 µs | 1 kHz | `IEC15ips` | 1968, current. |
| Reel-to-reel tape | NAB / EIA 15 ips (3180/50 us) | rise 50 µs, bass cut 3180 µs | 1 kHz | `NAB15ips` | 1953, current. |
| Reel-to-reel tape | NagraMaster 15 ips US (13.5 us) | rise 13.5 µs | 1 kHz | `NagraMaster15` | NagraMaster, US version. |
| Reel-to-reel tape | IEC1 / CCIR 7.5 ips (70 us) | rise 70 µs | 1 kHz | `IEC7p5ips` | 1968, current. |
| Reel-to-reel tape | IEC2 / NAB 7.5 ips (3180/50 us) | rise 50 µs, bass cut 3180 µs | 1 kHz | `NAB7p5ips` | 1965, current. |
| Reel-to-reel tape | Ampex home 7.5 ips (50 us) | rise 50 µs | 1 kHz | `Ampex7p5ips` | 1967 (EIA proposal). |
| Reel-to-reel tape | CCIR 7.5 ips pre-1966 (100 us) | rise 100 µs | 1 kHz | `CCIR7p5ips-old` | Up to 1966-68. |
| Reel-to-reel tape | IEC2 / NAB 3.75 ips (3180/90 us) | rise 90 µs, bass cut 3180 µs | 1 kHz | `NAB3p75ips` | 1968, current. |
| Reel-to-reel tape | IEC 3.75 ips 1962-68 (3180/140 us) | rise 140 µs, bass cut 3180 µs | 1 kHz | `IEC3p75ips-1962` |  |
| Reel-to-reel tape | DIN 3.75 ips 1962 (3180/120 us) | rise 120 µs, bass cut 3180 µs | 1 kHz | `DIN3p75ips` |  |
| Reel-to-reel tape | DIN 3.75 ips 1955-61 (200 us) | rise 200 µs | 1 kHz | `DIN3p75ips-1955` |  |
| Reel-to-reel tape | Ampex 3.75 ips 1953-58 (3180/200 us) | rise 200 µs, bass cut 3180 µs | 1 kHz | `Ampex3p75ips` |  |
| Reel-to-reel tape | Ampex home 3.75 ips (100 us) | rise 100 µs | 1 kHz | `Ampex3p75ips-home` | 1967 (EIA proposal). |
| Reel-to-reel tape | IEC / DIN 1.875 ips (3180/120 us) | rise 120 µs, bass cut 3180 µs | 1 kHz | `IEC1p875ips` | 1971, current. |
| Reel-to-reel tape | IEC / DIN 1.875 ips 1966-71 (1590/120 us) | rise 120 µs, bass cut 1590 µs | 1 kHz | `IEC1p875ips-1966` |  |
| Cassette | Cassette Type I (3180/120 us) | rise 120 µs, bass cut 3180 µs | 1 kHz | `CassTypeI` | IEC 1974, current. |
| Cassette | Cassette Type I DIN 1968-74 (1590/120 us) | rise 120 µs, bass cut 1590 µs | 1 kHz | `CassTypeI-DIN` |  |
| Cassette | Cassette Type II / IV (3180/70 us) | rise 70 µs, bass cut 3180 µs | 1 kHz | `CassTypeII` | 1970, current. |

Section types: *rise* = +6 dB/oct above the corner (zero), *fall* = −6 dB/oct above the corner (pole),
*no-shelf bass* = bass keeps rising below the corner (pre-RIAA "N" turnover, bounded by the infrasonic limit),
*bass cut* = −6 dB/oct below the corner.

Tape curves are expressed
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

## Support

QualiaEQ is free. If it is useful in your work, please consider a donation:
[Donate with PayPal](https://www.paypal.com/donate/?hosted_button_id=DZY384RV497CC) (PayPal account or card).
The same link is in the app's About screen (click the logo).

## Licence, attribution and citation

QualiaEQ — Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab.

QualiaEQ is free and open-source software under the **GNU Affero General Public License v3** (`LICENSE`), with
additional terms under section 7 (`NOTICE.md`):

- Copies and modified versions must keep the attribution **"QualiaEQ by Carlos Nascimento, Qualia Audio Lab"**
  and a link to this repository, in the About box and the documentation.
- Modified versions must be marked as modified and must not be presented as an original QualiaEQ release.
- The names "Qualia Audio Lab" / "QualiaEQ" and the logo may not be used to promote modified versions.

Under the AGPLv3, anyone who distributes the program, modified or not, must also make the corresponding
source code available under the same licence.

To cite QualiaEQ: *Nascimento, C. (2026). QualiaEQ: time-constant equaliser for audio transfer and
restoration. Qualia Audio Lab. https://github.com/qualiaaudiolab/QualiaEQ*

Feedback, bug reports and curve corrections are welcome through GitHub Issues.

## Third-party

See `THIRD-PARTY-NOTICES.md`: JUCE 8 (AGPLv3), pocketfft (BSD-3-Clause), Inter typeface (SIL OFL 1.1),
Steinberg ASIO SDK (GPLv3, standalone app only). VST is a registered trademark of Steinberg Media Technologies GmbH.
