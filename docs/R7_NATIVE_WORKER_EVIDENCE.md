# R7 native WAV worker evidence
The R7 committed queue and decoder blobs (3359f9d and 2b55524) were compiled with the actual JUCE 8.0.12 audio formats/audio basics/core modules from the recovered offline cache. WAV-only headless test configuration, no private audio or UI dependency.
- 48000→48000 stereo, 1103 frames; 44100→48000 mono, 1201 frames; 48000→44100 stereo, 1014 frames; 96000→48000 stereo, 552 frames.
- Maximum A/B error against the direct resampler for each fixture: 0. Loop wraps, disabling loop while playing, repeated seek/loop commands, final EOF and worker shutdown passed. Invalid file rejected and playback stopped.
- Added native test and headless build script to existing CI with public JUCE revision 29396c22c93392d6738e021b83196283d6e4d850. Local executed command used precompiled cached core and freshly compiled audio modules; CI wrapper rebuilds all four modules, CI outcome pending.
- Not a full VST3, FL Studio, or actual DAW callback qualification. The private dependency credential still blocks Windows/GUI CI. No changes to user-facing UI or separation DSP here.
