- 2026-12-02: Owner-authorized public Windows VST3 preview artifacts after successful validation. Repository visibility is recorded as access metadata rather than an upload restriction; private reference audio and research/model restrictions remain unchanged.

## Owner-test preview distribution tooling (November 19, 2026)

- Add a Windows PowerShell VST3 installer/update/rollback helper for the checksum-verified one-extraction preview package.
- Fix strict-mode handling for empty class-identity comparisons in the installer preflight.
- Validate provenance, strict JSON metadata, AMD64 PE32+ module structure, full package checksums and backup tree hashes before replacing an existing bundle.
- Add WhatIf, idempotent install, verified pre-update backup, rollback and non-destructive failure handling tests. This is unsigned owner-test preview tooling, not a commercial installer.
- Record repository visibility and artifact-access status in both package manifests. Original private-only artifact upload policy (superseded 2026-12-02).
- Add package-verifier tests for public, private, internal, unknown and unsupported repository-visibility states.

## 1.13.0 — Deterministic offline neural bounce and DSP/UX accuracy

- Run the same trained 48 kHz model on the non-real-time render thread when the host has declared offline mode before `prepareToPlay`; leave live playback on a nonblocking worker. No new dependencies.
- Share frame validation/timestamp handling across both modes, retaining the exact 2,880-sample alignment. Reject corrupt neural frames and re-prime after gaps in both modes.
- Make UI engine state and tooltip explain offline-vs-live neural processing. Rename model timings to match either execution mode. Keep compact geometry and existing automation IDs.
- Add accelerated stereo offline export tests, corrupt-frame recovery, sanitizer CI, and explicit host-state limitations in `docs/V1_13_OFFLINE_NEURAL.md`.

## v1.12 (2026-11-10) — Real-time safety and compact UI reliability

- Stop wasting neural inference CPU on frames that cannot reach the fixed-latency output deadline in accelerated offline rendering or model overload. Expired model frames are skipped and the **aligned classical fallback** remains in charge; no waiting, locks or model processing on the audio callback. New mock stalled-worker regression tests.
- Unify the 2,880-sample neural latency constant between transport and classical/bypass alignment, with compile-time protection against shorter-than-classical contracts.
- Preserve resize changes in the host session state. Move Solo/Mute pucks completely inside their visual panels at the 785×448 default editor size. Gate idle spectrum-meter redraws to avoid unnecessary UI CPU use.
- Add a compact post-mix **OVER** indicator for sample values above 0 dBFS, without clipping or limiting the floating-point audio. This is not an inter-sample true-peak meter.
- Add static geometry/default/resize checks for 75%, 100% and 150% editor sizes. Check actual Windows JUCE compilation separately; this test cannot substitute for rendered UI/FL Studio testing.
- Keep user parameter IDs, 0 dB defaults, 48 kHz neural model requirement, 2,880-sample latency and the same synthetic-trained model weights. **No demonstrated real-singing improvement**; Voice Reverb remains a heuristic estimate.

## v1.11 (2026-11-07)

- Constrained synthetic-model neural corrections after reference-based speech/music leakage tests showed large v1.10 regressions.
- Added repeatable real singing/isolated stem benchmark harness with measured null-vocal leakage, consonant onsets, optional known reverb send, and exact latency alignment.
- Added rights-aware candidate training script with artist-disjoint validation; no unverified real-audio weights shipped.
- Added neural-correction regression test and benchmark self-test in CI.
- Kept 60ms/48k fixed neural latency, classical fallback, 785x448 UI, and 0dB defaults.

## 1.10.0 — Engine-select UI and CPU-safe neural pausing

- Polished all three stem panels with clearer status and Solo/Mute affordances.
- Promoted DSP/AI model switch to the header, bound to existing engineMode ID.
- Suppress neural input and inference while using Classical or Bypass.
- Align resumed neural frames to original 480-sample boundaries after switching.
- Added a test-only counting backend for dormant state and mid-frame resumes.
- Preserve 0 dB defaults, 785×448 editor, existing automation and 2880-sample
  fixed neural latency; do not claim real-singing quality improvement.

## 1.9.0 — Real neural mask inference prototype (synthetic-trained, non-commercial-quality)

- Implemented an original tiny trained 64-band spectral mask MLP and a 48 kHz,
  960-window / 480-hop stereo WOLA inference backend on the existing asynchronous
  worker, with no OS locks or inference in the audio callback.
- Added Neural Experimental engine mode (default Classical) plus a 65% default
  neural strength to make auditioning safer. Saved project automation IDs and
  preset numbers are preserved. Existing projects get the classical default.
- A full model-on build reports a stable 2880 sample delay; allpass WOLA
  alignment error below 3e-7 in the isolated C++ test. Worker late frames
  still fall back to classical stems without variable host latency.
- Added repeatable original synthetic weight training, held-out synthetic
  benchmark and model CPU timing to neural CI. No real singing recorded or
  benchmarked, no third-party weights included; Windows JUCE/FL host unverified.

## 1.8.0 — Frame-valid neural inference, robust model recovery and input guards

- Reject whole corrupted or partially written neural output frames on the worker; never substitute silent model values for invalid frames.
- Reset/re-prime the recurrent backend after invalid output without shifting the fixed inference timeline. Add a UI diagnostic for rejected frames.
- Bound only RNNoise's int16-scaled input to ±1.0; guard standalone classical DSP against non-finite or excessively large input.
- Add injected NaN/Inf/overrange/incomplete-backend-output regressions; keep default 0 dB parameters, 785×448 UI and 1,024 / 2,880-sample host latency contracts.
- Revert exploratory mask changes after objective speech/noise and synthetic-stereo benchmarks showed worse SI-SDR; see `docs/V1_8_INFERENCE_SAFETY_AND_VALIDATION.md`.
- Windows JUCE and FL Studio remain unverified.

## v1.7 — Spectral prior, local-only spoken-speech QA and source audit

- Reviewed five supplied audio project archives, documenting license/weights uncertainties and live applicability; no third-party source or WAV content bundled.
- Added a time-normalized causal decision-directed spectral SNR prior in the classical mask estimator; no new host controls or lookahead.
- Added sample-rate-independent numerical regression for prior attack/decay and a real-Separator stereo offline render smoke test in CI.
- Added `tests/benchmark_speech_noise.py` (user-supplied reference ZIP required) and `tests/run_offline_render.sh` for controlled 48 kHz spoken-speech + noise SI-SDR comparisons.
- No interface size, existing preset defaults, parameter IDs or latency contract changes.
- Full validation and comparisons: `docs/V1_7_ADAPTIVE_SPEECH_BENCHMARK.md`.

## v1.6 — model source review, neural dropout concealment and paired benchmarks

- Audited the three uploaded open-source separation projects: all have permissive source licenses but lack trained checkpoints and require substantial reengineering for bounded 60 ms streaming.
- Fixed asynchronous RNNoise deadline-miss fallback that could briefly mix the classical stem with missing zero-valued neural samples. Added an allocation-free 240-sample correction crossfade and nonfinite/overrange output guards, plus complement-preservation tests.
- Added tests to the neural GitHub workflow and enhanced benchmark script with unprocessed-mixture SDR/SI-SDR baselines, paired variant score deltas, and synthetic WAV-alignment self-tests.
- Preserved 785×448 default editor, all 0 dB knob defaults, automation IDs, JUCE project setup and existing 1024/2880-sample contracts.
- No pretrained music/voice/reverb separator is supplied; real-vocal quality, native JUCE build, Windows and FL Studio remain unverified.

## v1.5 — Compact UI and low-register DSP polish

- Default scale 75% (785×448), APVTS stem gains 0 dB, unity factory preset, and 0 dB knob reset.
- Vector navigation/menu icons to avoid broken multi-byte Windows glyph rendering.
- Removed large readout outlines; tuned navy knob face and retained numeric editing.
- Energy-aware harmonic mask smoothing and low-register/DC voice-prior adjustment.
- New low-register FFT-bin leak regression and Linux shim CPU comparison.
- Preserved saved projects, automation IDs and both processing latency contracts.
- Full Windows VST3 build, FL Studio UI and real-vocal quality remain unverified.

# v1.4 — streaming neural integration and measurement framework

- Optional BSD-3-Clause RNNoise speech denoiser worker (48kHz/480-frame), with
  bounded SPSC queues, frame-level deadline policy, and no audio-thread model work.
- Explicit 2880-sample latency contract in neural-enabled builds, plus a
  1856-sample classical stem/bypass alignment delay and complementary stems.
- Added worker frame timing, deadline miss, queue drop counters and About status.
- Added actual/source-independent regression tests, mock RNNoise C ABI adapter
  compile check, objective real reference vocal benchmark and CPU profiler.
- Default Windows build unchanged/classical; no RNNoise weights/libraries bundled.
- Limitation: RNNoise is a speech suppressor, NOT a singing/ambience/reverb
  separator; actual Windows+linked RNNoise+FL Studio build unverified.

# Changelog

## 1.3.0 — JUCE FFT compatibility, stereo polarity and host bypass

- **Compile blocker removed:** the 1024-point forward/inverse buffers now use
  `juce::dsp::Complex<float>` and the documented `FFT::perform(Complex*,
  Complex*, bool)` interface. Earlier DSP test shims incorrectly accepted
  `float*`, concealing a likely Windows JUCE compile error. The shim now uses
  the *real* method signature so the same mistake fails in Linux CI.
- Voice analysis uses stereo Parseval energy (sqrt(mid²+side²)) rather than
  mid-only magnitudes. This preserves measurable voice detection for L=-R
  polarity-inverted and hard-panned audio. Complex masks still apply to the
  original L/R spectra, preserving output stereo position and complementary
  reconstruction. **This is not proof of perceptual vocal-separation quality.**
- Noise-history window rotation and exact-silence recovery now use durations
  expressed in seconds (instead of being hard-coded to 48 kHz frame counts).
- Display bands are logarithmically distributed in actual Hz, recalculated in
  prepareToPlay and averaged by bin count, not determined only by FFT bin index.
- Added `processBlockBypassed` to maintain host-native bypass on the same
  1024-sample timeline and 10 ms mixer transition as the plugin Bypass control.
- Added stereo polarity and hard-pan regression tests; verified the DSP with
  both GCC and Clang plus AddressSanitizer/UndefinedBehaviorSanitizer.
- Replaced embedded font binaries with common system font fallbacks so the
  project builds without redistributed font files or BinaryData font assets.
- All existing APVTS parameter IDs and factory preset indexes are unchanged.
  Windows CI workflow retained without modification.

**Verification limit:** The JUCE checkout cannot be downloaded in this runtime,
so compiling the VST3/Standalone against the actual JUCE 8 library and testing
in FL Studio must be done on the Windows runner. The standalone DSP regression
shim proves core numerical properties but cannot replace real host testing.

---

## 1.2.0 — UVR-informed real-time reliability update

- Reviewed uploaded UVR source architecture; added `docs/UVR_ARCHITECTURE_REVIEW.md`. No third-party models, weight files or ambiguously licensed code added.
- Sample-rate-dependent attack/release and voice tail time constants (44.1–192 kHz tested).
- Minimum-statistics estimator uses a guarded order statistic and ignores essentially silent windows; resets historical masks after sustained actual silence.
- Separates late-reverb evidence from generic spectral fluctuations: reverb now needs voice history **and** spectral decay, reducing stationary-tone misclassification in regression tests.
- Removes host clock queries from `processBlock` for editor activity detection; uses an atomic block counter instead.
- `StemMixer::snapToTargets` initializes gains, gates and bypass to recalled project values on `prepareToPlay`, avoiding unintended startup ramps.
- Resets stale meter activity when host re-prepares audio. Normalizes preset indices before array access and clamps recalled preset state.
- Adds synthetic decay/silence tests at 44.1, 48, 96 and 192 kHz, meter reset and saved bypass tests. Enables an ASan/UBSan CI regression step.
- Retains all existing APVTS parameter IDs, 1024-sample latency, VST3/Standalone formats and Windows `build.yml`.

**No trained model included.** The fallback remains an approximation, and Windows JUCE compilation / FL Studio testing still require CI and host validation.

---


## 1.1.0 — DSP stability, smoother masks, accurate UI feedback

- Replaced the naive per-bin noise-floor rise/fall logic with fixed-memory
  minimum-window tracking, temporal/frequency mask smoothing and a conservative
  late-energy estimate.
- Added rate-aware frequency weighting in the mask estimator.
- Precomputed the log-spectrum UI band mapping; avoided logarithms per hop.
- Prevented STFT startup synthesis before a complete input window exists.
- Smoothed Mono/Stereo parameter changes (12 ms) while retaining the original
  stereo signal for latency-aligned bypass (10 ms fade).
- Capped malformed or pathological input to a finite +/-8.0 amplitude before
  it enters persistent FFT history.
- Updated gain/Solo/Mute meters and button illumination to match audible state.
- Renamed the three quality choices to Gentle/Balanced/Strong to avoid the
  misleading claim that one mode has lower host latency. Parameter ID/index
  and all other parameter identifiers are unchanged.
- Added a standalone C++ DSP regression harness and a separate Actions job.
- Updated project version to 1.1.0. Preserved the existing Windows build job.

Known limits: The separator is a classical heuristic. No licensed neural model,
ONNX backend or learned voice/reverb stem separation is bundled. The fixed host
latency is 1024 samples. Windows JUCE/VST3 building and FL Studio integration
remain unverified until CI and DAW testing are run.
