# R5 preview transport qualification candidate
Recovered exact R4 source-only QA artifact (427f2c4), checksum-verified JUCE 8.0.12 offline kit and matching pinned GuidedTour/HeadlessUIRenderer/CMake files. No private dependency source or audio published. The private CI dependency credential is still required for Windows builds; local offline configuration succeeds.
- Worker-side centered polyphase Blackman-windowed low-pass sample-rate converter, shared coordinates for both A/B streams. Identity-rate path is exact; original-rate render/export is unchanged.
- Portable tests: 44.1↔48, 96→48, 192→8, 8→192 kHz, exact frame duration, identity, DC, 1 kHz relative error, selected stopband tones and four-stream worker timing. All tests and ASan/UBSan passed locally. The two measured stopband tones are not a full frequency-response certification.
- Packed generation/position/play cursor prevents stale callback writes after seek. Preview underrun fades to silence rather than injecting the unrelated host track. Playback stops on bypass or non-realtime render.
- No changes to separation masks, model weights, latency contract, parameter IDs or existing project state.
- Private recorded-vocal diagnostics found the current synthetic-trained neural candidate underperforming Live on both recovered takes. Preserve Live default. Independently aligned instrumental/wet-only references remain unavailable; no promotion based on private vocal-only evidence.
Native end-to-end, cross-rate file worker, GUI/host and long-session qualification remain necessary.
