# Interface & Audio Workspace R1
Baseline: 9f51afc6d60de9763bb577b8d2d8866e766a97b9; existing draft PR #10. Source-only candidate, not yet built or approved.
- Keep original geometry and DSP; label Live/Low Latency, Studio/Neural (experimental).
- Parameter history is message-thread only and scoped to editor lifetime. Explicit UI edits only; state restoration invalidates history. Undo/redo refuses conflicting current values (e.g. automation). Parameter IDs and legacy preset serialization retained.
- Gear replaces ellipsis; status is a diagnostic (not a limiter).
- Required validation: compile with JUCE 8.0.12, knob drag/wheel/text/double-click transaction grouping, automation and state restoration during editing, undo/redo conflict behavior, editor teardown mid-gesture, render all scales; Windows pluginval and FL Studio.
- Workspace pending: independent bounded offline render instance, aligned input/output monitor, file preview and lossless export; no fake waveforms or quality claims. Verify same shipping DSP and actual latency at each build configuration, not a fixed assumed latency. Native drag requires physical host qualification.
