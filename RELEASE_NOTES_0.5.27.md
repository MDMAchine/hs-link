# HOT-STEP LINK 0.5.27 beta: release notes

Downloads (attach to the GitHub release):

- `MDMAchine_HOT-STEP_LINK_0.5.27_beta_win.zip` sha256 `c3600db9f72cb2a05f3d783aec32e2a38ddcbf3281a33902abb6f04b24b47f56`
- `MDMAchine_HOT-STEP_LINK_0.5.27_beta_mac.zip` sha256 `ac90db224aa20386e515fd9cf2b4f2836b68e6ae8e00c04062eea6b9c11cdb0a`

Windows x64: VST3, CLAP, Standalone (`HOT-STEP LINK.exe`), not code-signed. macOS universal (Apple Silicon + Intel, 11 or newer): AU, VST3, CLAP, Standalone; ad-hoc signed, not notarized. Both zips carry the PDF manual. See INSTALL.txt.

## What changed in v0.5.27 -- 2026-12-15

Changes since v0.5.26. This list was drawn up from the commit history of the source; features marked "not tried by hand" have test coverage (against a stub server) but have not been used with a real server or in a DAW.

- Stems (keep / remove): a `stems` mode in the Mode box (ACE-Step only) with a Keep / Remove switch and a tick list of the stems the server reports in its status. The request carries the operation and the stem names, and the choice is saved. Generate is off, with the reason shown, when the server reports no stems or the backend is not ACE-Step; removing every stem is not sent, because the server refuses it. Each stem that comes back lands as its own take, named by the stem. The tick columns follow the longest stem name, so the server's 12 stem names fit. Not tried by hand.
- Take grid: each take cell shows the backend that made it as a small pill beside the name; it is dropped when the cell is narrow, and Auto or an empty label shows none.
- Source tempo: a loaded WAV that carries an acid tempo tag (30 to 300) uses it as the source tempo. A repaint in a plugin still refuses a loaded file.
- Take editor: Cut / Splice and the warp render now keep the take's In and Out fades (sine ramps, the same as crop); the WARP & QUANTIZE card says audio outside S/E is dropped; the footer cue is cut to fit a narrow slice, and the host-tempo cue no longer draws over the Result line.
- Standalone: the settings file lives in the folder named by `HSLINK_STANDALONE_SETTINGS_DIR` when that variable is set, so a test run does not touch the saved settings.
- Tests and tools: groups for stems, take generator label, fades, clip tempo, the settings folder and warp-limit cue; the stub speaks the server's stem shape; guards for the README and Manual picture names, the Mac plist keys in the built zip, and the host-status tables; a live-check preflight script; `run_standalone_scratch.ps1` can run the Standalone against a scratch settings folder.


Website: https://mdmachine.audio
Support: support@mdmachine.audio
