# Skell Separator — shared offline engine for Skell Motion

Keep this repository authoritative for separation. Do not fork a second stem algorithm into Skell Motion. The existing native C++ classical runner is the conservative offline baseline; the existing TinyVocalNet runner is experimental. Neither is a verified high-quality isolated singing-vocal model. The portable runner uses the production separator/mask code with the repository's FFT regression shim, not the shipping JUCE FFT or a VST3 host.

From a clean exact source checkout, with a local C++17 compiler:

```sh
python tools/build_offline_separator.py /local/skell-separator-offline
```

The optional `--engine tiny-neural-experimental` uses the existing original tiny model and worker source; it must not be presented as commercial singing separation. The builder verifies a stereo input/output reconstruction fixture and writes `separator-manifest.json` containing the exact source commit, binary SHA256, engine and fixed latency. It fails closed on incomplete output, incorrect latency, nonfinite samples, reconstruction mismatch or changed source. No weights or dependencies are fetched. Set `SKELL_MOTION_SEPARATOR_MANIFEST` to this trusted local manifest. Skell Motion pads the input for the known engine delay, removes exactly that delay from all three outputs, checks complementary reconstruction, and uses the estimated voice only while retaining the original residual mix. All audio stays local.

Next model milestone: independently licensed real singing training/validation, artist-disjoint holdouts, voice/instrument leakage, SI-SDR, transient preservation and actual wet-vocal separation. No auto-promotion of experimental weights. The VST3, automation IDs, latency contracts and presets are unchanged.
