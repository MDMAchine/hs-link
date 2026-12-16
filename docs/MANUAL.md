# HOT-STEP LINK user manual

Version 0.5.27 beta. This manual covers the plugin (VST3 and CLAP, which behave the same) and the Standalone application together; differences between the two are called out in each section.

---

## Overview

HOT-STEP LINK sends generation requests to a local HOT-Step server and plays back the results inside your DAW session. It does not generate audio itself: everything computational happens in HOT-Step. The plugin's job is to capture source audio, describe what you want, trigger generation, and let you audition and export the takes that come back.

![Main window](images/LINK_0.5.24_generate_settings.png)

The main window of the Standalone (v0.5.24) with no HOT-Step server running (the pill reads Offline) and the SETTINGS panel open. From left to right: the SOURCE, HOST SYNC, UNDERSTAND and INPUT cards; the GENERATE plate with its five backend cards; the PREVIEW and audition row; the TAKES and QUEUE column; and the COLLECTION chip bar along the bottom. The take list, take editor, audition and export work without a server. The Server URL in this picture is a test value; the default is `http://127.0.0.1:3001`.

This manual describes version 0.5.27. The screenshots were taken on 0.5.24 and have not been retaken; see [CHANGELOG.md](../CHANGELOG.md) and [KNOWN_ISSUES.md](KNOWN_ISSUES.md) for what changed since.

---

## Installing and first open

Windows: the files are not code-signed, so SmartScreen warns on the first run of the Standalone. Click "More info", then "Run anyway".

Mac: the Mac bundles are ad-hoc signed, not notarized. On first open macOS may block them. If so, right-click the app or bundle and choose Open, or go to System Settings > Privacy & Security and click Open Anyway. If Logic Pro does not list LINK, open Settings > Plug-in Manager, select it and click "Reset and Rescan Selection"; a failed scan usually means the first-open approval was missed.

---

## Status bar

When the plugin opens it connects to HOT-Step and starts a heartbeat every 3 seconds. The status bar at the top of the window shows whether the connection is live. Any good answer from the server counts as a sign of life: a heartbeat, a job poll, a submit, a backend switch or a finished take download. If no good answer has arrived for 10 seconds, or three heartbeats in a row fail, the plugin switches to offline state and shows the offline overlay with a Retry button. A server that has really gone away is therefore shown as offline 6 to 10 seconds later.

The status also shows which model is loaded in HOT-Step (`engineModel`) and whether a base (non-turbo) model is available. Mode availability follows from that: if only a turbo model is loaded, `lego` and `repaint` are greyed out.

The pill colour and label also track the current job state: grey `offline`, white `idle`, amber `queued`, blue `rendering`, and red `error`. The backend name appears inside the label when a job is running (`rendering (SA3)`). This was added in v0.5.12.

---

## Server URL and key

Click SETTINGS in the header to open the settings panel. It holds the Server URL, DAW key, Mode, strength, Backend and ACE model fields.

![Settings panel open](images/LINK_0.5.24_generate_settings.png)

The Server URL field sets the HOT-Step address. The default is `http://127.0.0.1:3001`. Change it if HOT-Step is on a different machine or port.

**Remote server, no key set.** When the Server URL points at another computer (anything but `localhost`, `127.x.x.x` or `::1`) and the DAW key field is empty, an amber note reading `Remote server, no key set` appears beside the fields. It is a heads-up only: it never blocks connecting. Enter the key from the HOT-Step machine to clear it. A blank Server URL gives no note, because a blank field is not a remote address. An address that is not a valid `http://` or `https://` URL gets the red outline instead (the red outline wins over the amber note), and the old address stays in use.

The DAW key field holds the `X-DAW-Key` value. If your HOT-Step instance has `HOTSTEP_DAW_KEY` set in its environment settings (its `.env` file, not `config.yaml`), enter the same value here. On HOT-Step 1.5.2 and later a key, once set, is needed from every caller, the same computer included; with no key the server answers only callers on the same computer. The key is saved to your user application data folder (`HOT-Step/LINK.settings`), not to the project file. This means the key does not move with a session you share.

Both fields are in plugin state and are saved and restored with your DAW project normally.

**Reference mode.** The Mode / strength row controls whether reference audio is used. Only ACE-Step reads reference audio (`src_audio`). When the backend is set to Auto, the note "pick a backend to use reference audio" appears next to the row and the strength box is inactive; with any other backend than ACE-Step the note reads "reference audio needs ACE-Step". The first time the plugin opens, the empty SOURCE waveform shows a short hint for the reference flow (click it to hide it for good; see "Quick start: using a reference track" in the README). When ACE-Step is selected, the strength box accepts a value from 0.0 to 1.0 (sent as `cover_strength`, default 1.00); type a value or drag the box. The ACE model selection (Turbo or Base) is remembered when you switch to a different backend and back.

---

## Modes

Three modes are available:

**text2music** generates a new clip from the caption alone. No source audio is needed. Available with any backend including turbo models.

**repaint** modifies an existing clip while keeping its structure. Requires a source clip and a region (start and end in seconds). Also requires a base (non-turbo) model in HOT-Step (`non_turbo_available`). The region defaults to the host loop region when one is set.

**lego** extends or varies a clip in a semantically consistent way. Requires a source clip and a base model. No region is needed.

When no base model is available, `repaint` and `lego` are greyed out and cannot be selected. Load a base model in HOT-Step to unlock them.

---

## Source clip

For `repaint` and `lego` the plugin needs source audio.

**In the plugin (VST3, CLAP):** click ARM (the red dot button under the SOURCE waveform) to arm recording. When the host plays, the plugin records the stereo output of the track it is inserted on. Recording stops at the loop end or when transport stops. A 32-second ring buffer handles faster-than-realtime bounces. After recording stops, the source is resampled offline to 48 kHz float WAV using a Lagrange interpolator. The SOURCE card draws the waveform, and a line under the buttons reads `Source: ready: <seconds> s` when the file is ready. Until a clip exists the waveform shows a first-run hint for the reference flow; click it to hide it for good.

Click ARM again while armed to cancel before recording starts.

**In the Standalone:** there is no track to record from. Either drag a WAV file onto the window or click Drop WAV... to open a file chooser. The file is used as-is; no resampling is applied until a generate request goes out.

**Header and button label.** The SOURCE header reads CAPTURED for a clip recorded from the host. It reads LOADED for a clip that came from a file (a dropped or picked WAV). With no clip the header is empty.

The third button in the row (to the right of Add as take...) is a status button. It reads CAPTURE while idle and WAITING... once ARM is pressed and the host has not started yet. While recording it reads STOP + KEEP: press it to end the capture now and keep what was recorded. When a clip exists it reads CAPTURED (or LOADED for a clip that came from a file), with the length in bars when the tempo is known (for example `CAPTURED 4 BARS`). It is only clickable while recording.

**Add as take...** lists a WAV of your own as a take, with no server needed: you can edit, audition, export and drag it out like any generated take. A file whose true peak is over -1.05 dBTP is listed as a guarded copy in the session folder at -1.05 dBTP; your own file is never written.

---

## The left column: HOST SYNC, UNDERSTAND and INPUT

Under the SOURCE card, three read-outs and one button.

**HOST SYNC.** TEMPO, METER and BARS as the host reports them (`120.00`, `4/4`, and the bar count). They read `--` while the host gives no position, and always in the Standalone, which has no host. The status bar at the bottom of the window repeats it (`Host sync: 120.00 BPM  4/4  ppq 0.00  STOP`, or `waiting for host`).

**UNDERSTAND.** KEY, TEMPO EST. and TAGS for the current source clip, filled by HOT-Step's understand job. They read `--` and `none yet` until it has run. The job needs a server.

**INPUT.** SOURCE names where audio comes from (`track input (pre-FX)` in a plugin, `dropped WAV` in the Standalone), and LEVEL is a small meter of the input level.

**RE-ANALYZE CAPTURE.** Runs the understand job again on the current source (a capture or a dropped WAV). It fills KEY, TEMPO EST. and tags only; it changes nothing else.

---

## Region (repaint only)

In the plugin, the region is taken from the host loop points when the host reports a loop. The region start and end are shown in seconds relative to the start of the source capture. If the loop is shorter than the source or the capture spans multiple bars, set it manually in the region fields.

In the Standalone, set the start and end times directly in the region fields (seconds).

The region must satisfy `0 <= start < end <= source length`. A validation error is shown if the values are out of range.

---

## Backend

The backend selector lets you choose which HOT-Step backend processes the request. `Auto` leaves the choice to whatever is active in HOT-Step. Selecting a specific backend makes it the active backend in HOT-Step when you press Generate, if it is not already: the status pill, which otherwise names the active backend (`Online (SA3)`, `Online (YuE2)`, `Online (ACE: <model>)`), reads `Switching to SA3...` for a moment, then the job is sent. The pill also shows this briefly when that backend is already active, while the plugin asks HOT-Step which backend is active; nothing is switched in that case. This changes the backend HOT-Step itself shows as active, so the next job from the HOT-Step window uses it too. Choosing a backend in the box or on a role card does not switch anything by itself; only Generate does. The first job after a switch takes longer, because HOT-Step frees the old model and loads the new one inside that job. If the switch fails, that job fails with one message starting `Could not switch to`, and the jobs queued behind it for the same backend are cancelled with a reason shown on each card; fix the cause and press Generate again. Jobs set to Auto are not cancelled.

**Expected times (warm, keep-models-loaded on, GPU0 RTX 4070 Ti Super):**

| Backend | 10 s, 1 take | 30 s, 1 take | 30 s, 4 takes (per take) |
|---|---|---|---|
| ACE turbo | ~4 s | ~4 s | ~3 s |
| ACE base | ~4 s | ~6 s | ~5 s |
| SA3 | ~4 s | ~6 s | 1 take only |
| YuE2 | ~82 s | ~65 s | ~32 s |

Times are from a controlled bench on that specific GPU. Cold-start (model reload) adds 6 to 18 seconds for ACE and 40 to 77 seconds for YuE2. Your times will vary.

**SA3 note:** SA3 ignores the takes setting and always returns one take per job. Requesting four takes sends four separate jobs internally.

**YuE2 note:** YuE2 ignores `duration_s` and generates roughly 51 to 68 seconds of audio regardless of the requested length. The facade trims the result to the requested duration with a 10 ms fade-out. Expect generation to take 1 to 2 minutes even for short clips. If you request 10 seconds, the full ~65 second render still happens before trimming.

**MiniMax-M3 note:** MiniMax-M3 makes a full song and ignores the requested duration (15 s asked, 20.1 s returned in a field test; 19.2 s and 22.3 s have also been seen). Its first job after a switch is slow because the model loads inside the job (about 5.5 minutes in the 2026-11-13 live run). Use a different backend if you need an exact length.

**HeartMuLa note:** HeartMuLa sings the lyrics you give it and makes one take per request. When HeartMuLa is picked, the Takes slider is limited to 1; if Takes was higher it is set to 1 and a note reads `HeartMuLa makes one take per request; Takes set to 1` for a few seconds. A job is also clamped to 1 take when it is sent. If the HeartMuLa model weights are not installed on the server, the job fails; the job line shows "HeartMuLa is not installed on the server (model weights missing)" followed by the server's own text.

**Settings a backend ignores.** When the selected backend does not use a control, the control is greyed and its tooltip says so (for example `MiniMax-M3 ignores Duration`). Today that is Duration for MiniMax-M3 (and Bars with it, since Bars sets the length), and the Avoid box for SA3 and YuE2. A server that reports its capabilities can grey other controls (BPM, Key, Time sig, Seed). When a take's length is more than 10 % and 2 s away from the one asked for, a note under the Takes list reads `MiniMax-M3 returned 20.1 s for 15 s asked` (the backend name and numbers vary) for a few seconds.

**VRAM note (SA3 + YuE2 together):** if keep-models-loaded is on in HOT-Step and you switch from SA3 to YuE2 (or vice versa), both models may try to stay resident simultaneously. On a 16 GB GPU this can cause an out-of-memory error for YuE2 batch jobs. If you see a VRAM error, unload models between backends in HOT-Step's settings or turn keep-models-loaded off.

---

## Role cards

Five cards at the top of the Generate plate are shortcuts for the Backend, Takes and ACE model settings. Clicking a card changes those settings exactly as if you had set them by hand, and nothing else:

| Card | Sets | Leaves alone |
|---|---|---|
| SA3, quick sketch | Backend = SA3, Takes = 1 | everything else |
| YuE2, 4-take garden | Backend = YuE2, Takes = 4 | everything else |
| ACE base, lego / repaint | Backend = ACE, ACE model = Base | Takes, Mode and everything else |
| MiniMax-M3, full song | Backend = MiniMax-M3 | everything else |
| HeartMuLa, sung lyrics | Backend = HeartMuLa | everything else, including Takes (see the clamp below) |

The ACE card does not change the Mode; its subtitle only names the modes that need ACE. It sets ACE model to Base even when Base is greyed out in the ACE model selector (the server reports no base model); the card does not check the server. A card, or a Backend entry, for a backend the connected server does not list is dimmed, and the Backend box's tooltip names the missing ones.

The highlighted card follows the Backend setting and is not stored on its own: SA3, YuE2, ACE, MiniMax-M3 or HeartMuLa lights the matching card, Auto lights none. Changing the Backend selector, loading a preset, switching A / B or reopening a project updates the highlight. The Backend selector stays in the Setup plate; the cards sit on top of it.

## ACE model

Picks which ACE-Step DiT the server uses. Auto sends nothing (the server keeps its loaded model), Turbo sends `model: "turbo"`, Base sends `model: "base"`. The field is sent only when Backend is ACE; SA3, YuE2, MiniMax-M3 and HeartMuLa never get it. Lego mode always sends Base (the server rejects turbo with lego), so Turbo is greyed out with a tooltip while lego is selected. Base is greyed out when the server reports no base model. The job status line shows the DiT the server actually used (`DiT <name>`) when the server reports it.

## Duration and takes

The Duration slider sets the requested clip length in seconds (5 to 240, default 30, sent as `duration_s`). For YuE2 this is used only as a trim ceiling; the full render time is independent of duration. MiniMax-M3 ignores it (see the Backend section).

**Bars.** The Bars box beside Duration sets the length in bars instead of seconds: the plugin works out the seconds from the BPM and the host time signature (4/4 when there is none) and sends that as the duration, kept inside 5 to 240 s. `Off` (0, the default) means Duration is used. A Bars value overrides the host loop length. The box is greyed, with a tooltip, for a backend that ignores BPM or duration. The Loop button next to it ("Match host loop") sets Bars to the length of the host loop in whole bars. It is available only in a plugin, with the host playing a position, with looping turned on and a loop of at least one bar; otherwise its tooltip says what is missing.

The Takes slider sets how many takes to request (1 to 8, default 4). SA3 ignores this and returns one. ACE runs takes as serial jobs. YuE2 batch-4 is the most efficient for generating multiple takes.

## Guidance and steps

Two rotary knobs in the Generate row let you tune the generation engine directly. Both default to Auto.

**Guidance (0 to 20, default Auto).** Controls how strongly the engine follows your caption. Higher values push the result closer to what you wrote; lower values give the engine more freedom to interpret it. At Auto the knob is at its far-left position and no guidance value is sent, so the server uses its own default. When you move the knob off Auto, the value is sent as `guidance` in the request, clamped to the 0 to 20 range.

**Steps (1 to 300, default Auto).** Sets the number of diffusion steps. More steps can improve detail at the cost of a longer render time; fewer steps are faster but may be rougher. At Auto the knob is at its far-left position and no steps value is sent. When set, the value is sent as `steps` in the request.

Sessions saved before v0.5.14 load both controls as Auto.

---

## Caption

The Caption box describes the music you want. It is saved with the project, so it is still there after a project reload or after closing and reopening the plugin window.

**History.** The History button at the right end of the Caption label row opens a menu of the 20 most recent captions that were sent in a job (newest first, long ones cut to 70 characters); pick one to put it back in the Caption box. The menu also keeps up to 24 tags: "Add ... as a tag" stores the highlighted text, or the whole caption when nothing is highlighted, as a tag (40 characters at most), and "Remove tag" deletes one. Each tag shows as a small chip in the label row; click a chip to add its text to the caption. History and tags are shared by every LINK instance and are kept between sessions.

**Avoid.** The Avoid box under Caption holds what the music should not have. It is sent as the negative prompt and, on ACE-Step, acts only when Guidance is above 1. SA3 and YuE2 have no such field: with either picked the box is greyed with a tooltip and nothing is sent. Avoid is saved with the project.

## Lyrics

The Lyrics box under Caption takes multi-line lyrics (section tags like [verse] are passed through as typed). Leave it empty, or tick Instrumental, and no lyrics are sent, so the server makes an instrumental. Ticking Instrumental keeps the text but greys the box out. Lyrics are saved with the project.

## Seed and key

The Seed field fixes the generation seed (0 to 9007199254740927, sent as `seed`). A larger number is refused: the footer of the Collection panel reads `Seed too large: max 9007199254740927` the field keeps the number you typed with a red outline, the seed in effect stays, and Generate is blocked (the job line reads the same text and no job is sent) until the field holds a valid seed or is empty. Tick Random (or leave the field blank) to let the server pick a new seed each generate; the seed is then omitted from the request. Dice rolls a new fixed seed. When the server reports the seed used for each take, the job line shows it (for example `seed 11, 12`). When it reports the same seed for every take of a job with more than one take, the line reads `seed 11 requested (per-take seeds not reported)`: the server reported one seed for the whole batch, it is the seed that was requested, and per-take seeds were not reported, so the takes may or may not share it. In a list, a take without a reported seed reads `unknown` (`seed 5, unknown, 7`). When no seed was reported for any take, as with Random, the job line shows no seed at all.

The Key menu sends a musical key such as `A minor` (field `key`). Auto omits it. Both settings are saved with the plugin state and are not automatable.

**Variation (0 to 100, added v0.5.13).** At 0 every Generate call sends the same fixed seed. Higher values step the seed by 8 to 1000 per generate and per "+4 more like take N", derived deterministically from the base seed. A random seed (no fixed seed set) is not affected by the Variation slider. This lets you explore variations of a fixed starting point without having to adjust the seed by hand each time.

## Level

The Level box next to Key sets what happens to the peak level of takes (default Peak guard). It applies to every new take that arrives, to a file you add with Add as take..., and to Export WAV; the gain used is shown on the job line.

- **Off:** takes are left untouched.
- **Peak guard:** a take whose true peak is over -1 dBTP is turned down until it sits at -1 dBTP; quieter takes are not changed.
- **Normalise -1 dBTP:** every take gets the gain that puts its true peak at -1 dBTP, which may turn it up.

An added file whose true peak is over -1.05 dBTP is always listed as a guarded copy, whatever Level says; your own file is never written.

## Generate and cancel

Click Generate to submit the request. The job label shows the current state: queued, running, and progress as it polls every second. A queue position is shown when other jobs are ahead.

Click Cancel to send a cancel request. The server stops the current take and skips pending ones. Already-completed takes remain available. The job ends in state `cancelled` (all takes cancelled) or `partial` (some takes completed before cancel).

---

## Generation queue

The Queue panel, below the job card, lists every generate job in the current session. Jobs are sent to the server one at a time, in the order they were submitted.

**Queueing more jobs.** While a job is running, clicking Generate submits a new job rather than blocking. The new job waits in the queue until the earlier one finishes. Up to 8 jobs can wait at a time. If 8 are already waiting, the job label shows "Queue full: 8 jobs waiting" and the submit is rejected until a slot opens.

**What each card shows.** Every generate job appears as a compact row:
- A job number (`#1`, `#2`, ...) and the caption (or "(no caption)" if empty)
- A state label: `queued` (waiting its turn), `switching` (asking the server which backend is active and, if it is another one, to make the chosen backend active, before the request is sent; a job never reads `sending` before `switching`), `sending` (the request is being sent to the server, including the upload of a source clip), `running` (accepted by the server, or finished there with takes still downloading), `done`, `partial` (cancelled after some takes had completed; those takes are kept), `failed`, or `cancelled`. The job card header above the queue shows the same word for the selected job (`Job partial`, `Job sending`); only during a backend switch does it differ, reading `Switching to SA3...` where the row reads `switching`
- A takes counter showing how many takes have downloaded out of the total requested (`2/4`, for example)
- Progress text on a running job: `Loading model...` while the server loads the model, then the percent done and the time left, for example `45%  ETA 12 s`. When the server gives no time left, the plugin estimates one (`ETA ~12 s`) once the job is over 10 % done and has moved on; before that only the percent shows. The job card above the queue shows the same text.

**Removing a waiting job.** A job that has not yet been sent to the server shows a small `x` on the right side of its card. Clicking `x` removes it from the queue; it is never sent. The `x` goes away as soon as the plugin starts sending the job (state `sending`): from then on the job cannot be removed, only cancelled. Jobs that are running or finished do not show `x` either.

**Cancelling the running job.** Click the Cancel button in the job card area. This cancels the job currently in flight. If the job is still in state `sending`, the cancel is kept until the server has answered with a job id and is then sent for that id. Once that job ends (as `cancelled` or `partial`), the next waiting job in the queue starts automatically.

**Finished jobs and their takes.** Once a job finishes, its card stays in the list. At most 8 finished cards are kept. When a ninth job finishes, failed and cancelled cards that have no takes are removed first (oldest first, except the card of the job that finished most recently, so its error stays readable; this is the job that ended last, wherever its card sits in the list), then the oldest remaining finished cards. Removing a card removes only the card: the takes of that job stay in the Takes grid, starred or not, and their files stay in the stable folder. Clicking a finished card filters the Takes grid to show only the takes from that job; this works only while the card is still in the list. Clicking the same card again clears the filter and shows takes from all jobs.

**Queue is not saved.** The queue exists only in memory. When the plugin is closed, when the DAW unloads the plugin, or when the project is closed, all queued and finished job records are lost, and so is the Takes grid's list. Every take is copied to the stable folder as soon as its download completes, whether or not the plugin window is open, so the files of downloaded takes remain on disk. The exception is a take whose copy fails; see the next paragraph.

**When a take cannot be saved.** If the stable folder cannot be written (disk full, Windows Controlled Folder Access, a path that is too long, an offline network drive), the take is still shown in the Takes grid with a `NOT SAVED` badge. You can audition it, star it and use Export WAV on it. It cannot be dragged to the DAW until it is saved; a drag attempt shows the reason in the cell. A notice under the Takes grid says how many takes could not be saved, which folder could not be written and which temporary folder holds them. The plugin tries the save again in the background every 10 seconds, slowing to once a minute while it keeps failing; the Retry save button tries at once. When the save succeeds the badge and the notice go away. A saved take stays in the grid even if its file is later deleted or moved by hand; clicking it or exporting it then shows that the file is missing in the Collection footer. No new save attempt is started while the plugin closes, and a save that is already running is stopped: the copy of the audio stops part-way (it is checked about every megabyte), no further file operation is started, and on Windows the plugin asks the system to cancel the file operation that is in progress. Closing a project therefore does not wait for a take to finish copying. Whether a network drive that does not answer lets go of an operation in progress is up to the system; if it does not, closing waits for that one operation. A save stopped this way removes its partial file and the take stays unsaved. If the drive does not answer the removal within a second, a file ending in `.part` can be left in the take folder; the plugin never shows or loads it and it can be deleted. A take that finishes downloading while the plugin closes is not saved either; it is handled like any other unsaved take.

A finished download is renamed from `<name>.wav.part` to `<name>.wav`. If another program holds the file at that moment (a virus scanner, a search indexer, a sync tool), the plugin tries the rename again for about 1.5 seconds. If it still fails, the take is kept and nothing is shown as failed: it is saved to the stable folder under its normal `.wav` name and can be auditioned, starred, exported and dragged like any other take. Only its copy in the temporary folder keeps the `.part` ending. If it cannot be saved either, it is handled like any other unsaved take, including the recovery at the next start, where it is recovered under its `.wav` name.

If the takes are still unsaved when the plugin closes, their temporary session folder is kept and is not removed by the 24 hour cleanup while it holds a take that has not been saved. The next time the plugin starts (in any project), it takes over that folder once the instance that made it is no longer running, and saves each unsaved take into `Documents/MDMAchine/HOT-STEP LINK/takes/recovered_<session>/`, the same way it saves a new take, retrying in the background if the save fails. The same applies if a project is closed in the instant between a take finishing its download and its save to Documents. A take that is already recorded as saved (a line in the folder's `saved.log` with its name and size) is not copied again. A `.part` file that holds a complete download is recovered too, under its `.wav` name. Capture recordings (`source_<number>.wav`) and files of zero bytes are never treated as takes. Once every take in the folder is saved, the folder is removed. It is left alone, and one line naming the folder and the first file in the way is written to the log, when it holds anything the plugin cannot prove is safe to delete: a file or folder it does not know, a cut-short `.part`, or a take with no saved record. Such a folder stays until you look at it and delete it yourself. Until a take has been saved or recovered, its only copy is in the temporary folder, so use Export WAV for anything you need to keep while the notice is showing.

---

## Takes grid

The TAKES header shows the number of takes in the list. The list has its own controls: a sort box (Newest, Starred first, Tempo) and a Starred only toggle that hides every take without a star. Below the grid are `+4 MORE LIKE` (four new takes near the selected take, with seeds just past its seed) and `CLEAR UNSTARRED` (moves every unstarred take to the Deleted folder; one Undo brings them all back; it says `Nothing to clear: every take is starred` when there is nothing to move).

**Keyboard browse.** With the take list focused: the arrow keys move the selection through the grid and audition each take as it is reached, like a sample browser; Space starts or stops the take under the selection; S stars or unstars it. At the first or last take the key does nothing. The keys act only while the list has focus, not while a text box does.

Takes appear as cells in the scrollable grid as they download. Each cell shows a waveform thumbnail, a star toggle, a `+` button for the Collection and an `x` button to delete the take. Click a cell to select that take for audition. Click the star to mark it as a keeper. A new take (a finished job, Add as take, or a take made in the take editor) is selected as it arrives. A plate at the lower right of the waveform shows the take length in seconds, for example `15.0 s`.

![Takes grid with a take added](images/LINK_takes.png)

**Fit-to-bars score (added v0.5.13).** Each cell shows a `fit 0-100` score in the lower right corner once the tempo has been measured. It is the product of how close the take's length is to a whole number of host bars and how close the measured tempo is to the host tempo. A score near 100 means the take is close to a whole number of bars at the host tempo. The score is 0 when no host tempo is set.

Measured tempo: after a take has downloaded, the plugin measures its tempo in the background and shows a small tag in the lower left corner of the waveform. While it works the tag reads `bpm ...`. Then it shows the measured tempo to two decimals and how far the beats wander from a fixed grid at that tempo, for example `123.77 bpm  6 ms`. Green: steady and sure. Amber: usable, check it by ear (the drift is above 15 ms or the detector is less sure). Red `wanders 85 ms`: the tempo moves too much for one number. Red `tempo ?`: no beat was found (pads, noise, very short takes); no number is shown then. The tempo in the take's file name is the one that was asked for, not the measured one. A mark between the tempo and the drift says how the measured tempo relates to the one that was asked for: `x2` (for example `140.02 bpm  x2  4 ms`) means the take plays at double the asked tempo, `/2` at half of it. No mark: the same octave as asked, or a tempo that is no half or double of it. A take whose file cannot be read (damaged, empty, removed during the read) shows `tempo ?` too. The measurement can be off by half or double; it only reads the take and never changes the file.

Tempo from the file name or the host: when the measurement gives no tempo it stands behind (`tempo ?` or `wanders`), the plugin looks for a tempo in the take's file name, and when the name has none, takes the tempo of the host. The tag then names where the tempo comes from, in amber: `120 bpm (file name)` or `98 bpm (host)`. A measured tempo always wins and reads as before, without a source. Accepted in the file name, upper or lower case: `120bpm`, `120_bpm`, `120-bpm`, `120 bpm`, `bpm120`, `bpm_120`, `bpm-120`, `bpm 120`, and the same with a decimal point (`120.5bpm`). The tempo must stand on its own (not inside a longer word or number, so `x2120bpm` is not a tempo), lie between 40 and 300, and carry `bpm`: a bare number is not a tempo. When the name holds several, the first one counts. The name is the take's own file name, the one shown in the cell; for takes made by the plugin that is the tempo that was asked for. The host tempo is used only while the host reports a position, must lie between 40 and 300, and is taken once, when the measurement ends: the take keeps it and does not follow later tempo changes of the host. With a file name or host tempo the take editor shows beats on the ruler and Snap to grid works; the beats are counted from the start of the file, since no downbeat was measured. `tempo ?` stays only for a take with no measured tempo, none in the name and no host tempo; grid snap is off only then. Note: a take made by Stretch to fit keeps the tempo before the stretch first in its name, so if its measurement is not sure, the file name gives that older tempo.

The grid keeps the takes of every job of the current session, including jobs whose queue card has been removed. It holds up to 256 takes. Past that, the oldest take that is not starred and not selected for audition leaves the grid; its file in the stable folder is not deleted. Starred takes never leave the grid during a session.

Starred takes are saved in the plugin state so they survive project reload. The star state persists even after you restart the DAW.

**Deleting a take.** Each cell has three small buttons at the top right: `x` (delete), `+` (keep in the Collection) and `*` (star). Click `x` to delete that take. It leaves the grid at once, and a line under the grid reads `Deleted <name>. It moves to the Deleted folder in a few seconds.` with an Undo button. For about 8 seconds Undo puts the take back where it was; nothing has happened to its file yet. After that the take's WAV is moved into a folder named `Deleted` that sits in the same folder as the WAV. The take does not come back into the grid by itself; a saved take can be got back by moving the file out of `Deleted` by hand. A take with the `NOT SAVED` badge can be undone only within those 8 seconds: its file is gone when the plugin closes (see below). If the file cannot be moved, it is left where it is, the take is kept in the grid and the footer of the Collection panel reads `Could not move <name> to the Deleted folder. The take was kept.`

**The Deleted folders.** LINK does not use the Windows Recycle Bin, and it does not delete a saved take or a Collection item itself. A deleted file is renamed into a `Deleted` folder next to where it was:

- A saved take: `Deleted` inside the stable folder that holds the take's WAV. It stays there until you empty that folder by hand.
- A take with the `NOT SAVED` badge: `Deleted` inside that session's temporary folder (`HOT-STEP_LINK/session_...` in the system temp folder; builds up to 0.5.25 used a different folder name there). That session folder is temporary: it is removed when the plugin closes, and its `Deleted` folder goes with it. So a deleted unsaved take can be undone only within the undo window, and its file is gone when the plugin closes. No session folder is left behind in the system temp folder for it.
- An item removed from the Collection: `Deleted` inside the Collection folder (`Documents/MDMAchine/HOT-STEP LINK/collection/Deleted`), the WAV and its info file. They stay there until you empty that folder by hand. If the WAV is in use or cannot be moved, nothing is moved (`Could not remove <name>: audio file in use or could not be moved, both files kept`). If the info file cannot be moved, the WAV is put back and the item stays in the Collection (`Could not remove <name>: info file could not be moved, both files kept`). In the rare case that the WAV cannot be put back either, the item is removed, the WAV is in `Deleted`, and the footer says that its info file is still in the Collection folder.

LINK never empties the `Deleted` folder of saved takes or of the Collection, and never overwrites a file in a `Deleted` folder: a second file with the same name is stored as `name (2).wav`, `name (3).wav` and so on. You empty these two kinds of folder by hand when you want the disk space back. Files inside `Deleted` are not shown in the grid or in the Collection.

- Only one delete can be undone at a time. Deleting a second take moves the first one to its Deleted folder straight away, and so does closing the plugin window. Closing the project does it too.
- A starred take cannot be deleted. The footer of the Collection panel says `Unstar this take to delete it`. Remove the star first.
- A click on `x` that is refused (starred take, a take that is still being saved) changes nothing else: a take you deleted just before keeps its Undo and its time.
- If a deleted take is starred again before its file is moved (for example the host restores an earlier plugin state that had the star), the file is not moved. The take comes back into the grid and the footer of the Collection panel says `Kept <name>: it is starred. Unstar it to delete it.`
- Two takes with the same name are deleted one by one: `x` acts on the cell you clicked.
- A take you added to the Collection with `+` can be deleted. The Collection keeps its own copy of the WAV, and that copy is not touched.
- If the take being deleted is the one selected for audition, audition is switched off first.
- If the file cannot be moved to the Deleted folder, for example because the DAW has the clip open after you dragged it to a track, or because the folder cannot be created, the take comes back into the grid and the footer of the Collection panel says so. The file stays where it was.
- A take whose file is already gone is simply removed from the grid. That is done only when LINK can see that the file is not there: the file is missing from its folder, or its folder itself was removed and a folder above it can still be read. If the drive cannot be reached (drive unplugged, network share gone, no access) or the path runs through a link or mount point, the take is kept in the grid with the `Could not move ...` message.
- A take that has just finished downloading can refuse for an instant with `This take is still being saved. Try again in a moment`.
- A take with the `NOT SAVED` badge has no copy in the stable folder; deleting it moves its temporary file to the Deleted folder of the session's temporary folder, which is removed when the plugin closes (see above).
- Takes of jobs that are still running are not affected by deleting another take.

Deleting does not remove the copy in the temporary session folder of a take that was saved; that folder is removed when the plugin closes, as before. The delete button and the Undo row were built without a look on screen; their fit at the smallest window size has not been checked by eye.

---

## Collection

The Collection is a curated store of takes you want to keep across sessions. It appears as a chip bar at the bottom of the plugin window (added v0.5.12; it was previously a panel inside the Setup plate).

**Adding a take.** Click the `+` button on any take cell. The footer shows `Added to Collection: <name>` briefly. A copy of the WAV and a small info file (`.info`) are written to `Documents/MDMAchine/HOT-STEP LINK/collection/`. The collection keeps its own copy; deleting the take from the grid does not remove the collection copy.

**The chip bar.** Shows the total count and, while a filter is active, the filtered count. Filter chips: `ALL`, `SA3`, `YuE2`, `ACE`, and a `*` (starred) toggle. A search box filters by name, caption and tags. One chip per saved take is visible while scrolling the bar. Click a chip to select that item; click again to play it back (audition works the same way as takes in the grid). Drag a chip to drop the WAV onto a DAW track.

**Removing an item.** Click the `x` on a chip. The WAV and its info file are moved into a `Deleted` subfolder inside the collection folder. LINK never empties that folder automatically; delete the files by hand when you want the space back.

---

## Take editor

Click **Edit take** in the Takes header row to open the take editor for the selected take. The editor covers the Generate area; the Source, Takes, Queue and Preview areas stay usable while it is open. The editor works offline, with no HOT-Step server.

![Take editor open on a one-bar kick loop](images/LINK_0.5.24_take_editor.png)

The editor is laid out in five zones: a header strip, a waveform panel with a floating GRID EDIT panel to its right, a transport row, two rows of framed cards, and a footer strip.

**Header strip.** The take file name and file info appear on the left. The POS readout shows the playhead position as bar.beat.tick and seconds (for example `0.4.4 | 0.000 s`). Undo and Redo step through the edit history. Close keeps the current crop points and returns to the main view.

**A/B: original against edit.** A button left of Undo, labelled `A: Edit` or `B: Orig`, compares what you hear against the untouched take. It is not the same as the A and B preset slots in the main window header. A is the edit as it stands (crop, fades, gain, reverse, warp). Click it (or press Ctrl+B) to switch to B, the untouched take at the same position, level matched to the edit so the comparison is not decided by loudness. Click again or press Ctrl+B to switch back. Pressing Play puts it back on A.

**Waveform panel.** The panel holds a ruler in seconds, the warp marker lane, the loop lane, and the waveform (two lanes for stereo). The `S` and `E` crop handles mark the start and end of the crop; the area outside them is dimmed. Drag a handle to move it; Shift + drag places it freely. Handles cannot get closer than 20 ms. Click or drag in the loop lane to set a loop region (green flags with a bar between them). Below the waveform, an overview strip lets you jump to any part of the take by clicking it, and a scroll bar scrolls the view.

**GRID EDIT panel.** A floating panel to the right of the waveform holds the grid controls.

- **BPM.** Shows the current grid tempo as a large value (for example `120.00`). Drag the field vertically to adjust; hold Shift for fine steps.
- **CONF.** A bar that fills according to grid quality. When a grid has been measured it also shows a confidence percentage (for example `92%`). Three indicator dots show which mode the grid detector is in: AUTO (tracked automatically), RAW (using the raw measurement), or LOW (below the confidence threshold).
- **AUTO-WARP.** Sets the grid to the measured tempo and downbeat, then places warp markers on the tracked beats. Below medium confidence the markers stay on the grid.
- **Set 1.** Puts the downbeat at the current playhead position. Alt + click on the ruler puts it there instead.
- **Nudge earlier / nudge later.** Shift the grid by 1 ms (hold Shift for 10 ms). Ctrl + drag on the ruler drags the grid offset freely.
- **/2 / x2.** Halve or double the grid tempo.
- **+PIN / -PIN.** Add or remove a pin marker to lock a drift section of the grid.

**Transport row.** Below the waveform panel: Play, Stop, Loop, Loop /2, Loop x2, Click, Snap, Zero-X, zoom out (-), zoom in (+), Fit and Loop zoom.

Play starts audition from the current position. Stop halts it. Loop repeats the loop region (or the whole take when no loop is set) until Stop. Loop /2 halves the loop length; Loop x2 doubles it; the loop start stays. Click adds a metronome click on the grid beats to audition only; it is not written to any render. Snap makes dragged handles and loop flags jump to the nearest beat of the grid tempo. Zero-X makes Send to takes move each cut to the nearest zero crossing within 3 ms to avoid clicks; after each send the result line shows how far each cut moved. The zoom buttons and the mouse wheel change the waveform magnification; Shift + wheel scrolls.

**TIMING & GRID card.** The left card in the first row.

Grid BPM: a number box (-/value/+) that sets the grid tempo. Next to it, Offset shows how far the downbeat has been nudged (for example `0 ms`). Host BPM shows the tempo reported by the host (`--` when unavailable). Reset grid returns to the detected grid. Target BPM: sets the tempo used for Fit to bars and Stretch to fit. Fit to bars shows how many whole bars the crop covers at the target tempo and what is left over. Stretch to fit makes a new take, time-stretched with pitch kept, to exactly that number of bars at the target tempo.

**WARP & QUANTIZE card.** The right card in the first row.

WARP (the lit button in the card header) enables warp preview; the take plays with the warp markers applied. Warp to host moves the markers so the whole take plays at the host tempo. Select in loop selects all warp markers inside the loop region. Reset markers puts all markers back at their original positions. Warp res: a number box sets the grid resolution for the warp lane. Strength: how far each selected marker moves toward the grid on a Quantize operation. To: the note value to quantize to. Quantize moves the selected markers. Apply warp makes a new take with the warp rendered in; it renders only the S/E crop section.

**FADES & LEVEL card.** The left card in the second row.

In (ms): fade-in length at the crop start (sine curve, 0 to 2000 ms). Out (ms): fade-out length at the crop end. Xf (ms): crossfade length at the loop seam (equal power, 0 to 500 ms). Gain (dB): overall level shift (-24 to +24 dB). Normalize sets the gain so the peak of the cropped take is -1 dBFS. Rev plays and renders the cropped take backwards. Peak shows the peak level of the cropped take after gain is applied. All level settings apply to audition, Send to takes and Export loop, can be undone, and are cleared by Reset.

**REGION & SPLICE card.** The right card in the second row.

The Start, End, Length and Frames readouts show the current crop boundaries in seconds and in raw sample frames.

Repeats: a number box sets how many times Export loop plays the loop region in the new take. The Export loop button label shows the current count (for example `Export loop x8`).

**Cut / Splice** removes the loop region from the take and joins the two remaining ends with an equal-power crossfade. The result is a new take that plays through without the looped material. The crossfade length comes from the Xf setting in the FADES & LEVEL card.

**Export loop** renders the loop region the set number of times and writes the result as a new take in the Takes grid.

**Footer strip.** Runs along the bottom of the editor. The readout area shows the crop and loop positions (for example `Crop 1.440 s to 6.400 s (4.960 s)  Loop 2.400 s to 4.960 s (2.560 s)`); when an action completes, a result line replaces it briefly. Reset puts the S and E handles back at the file ends and clears the loop and all level settings. Cancel restores the crop points from when the editor was opened. Send to takes applies the crop, fades, gain and reverse settings and writes the result as a new take.

---

## Audition

The Preview panel (right column) draws the waveform of the selected take once it has loaded, with a white playhead line that follows audition playback. With no take selected it reads "Select a take to see its waveform" and audio passes through.

Click Play to audition the selected take. Play is shown in every mode and always restarts the take from 0. By default the preview runs on its own clock, so it plays while the host transport is stopped (since v0.5.8). Preview stops when the plugin window closes.

**Follow host transport:** this plugin parameter (off by default) brings back the older host-gated preview: the take plays only while the host plays, in sync with the host transport, starting at the playhead position where it was requested (the anchor PPQ).

**Level match:** the Level match toggle matches each take to the RMS of the captured source, or to about -18 dBFS RMS when there is no capture. This makes quick A/B comparisons more useful. The gain applied is shown next to the toggle. Level match is on by default; you can automate it via the plugin parameter.

The take is resampled to the host rate on load (Lagrange interpolator). There is a 10 ms crossfade on take switch to avoid clicks.

**Standalone:** audition uses an app-owned transport clock rather than a host playhead. Click Play to start and stop. The same level-match and crossfade behaviour applies.

---

## Drag to timeline and Export WAV

Drag any take cell out of the grid and drop it directly onto a track in your DAW. The dragged file is the take's copy in the stable folder (`Documents/MDMAchine/HOT-STEP LINK/takes/<session>/`), so it persists after the plugin closes and the temp session folder is cleaned up. A take with the `NOT SAVED` badge has no such copy yet and cannot be dragged.

The stable file name encodes the caption, backend, take number, and BPM, and ends in a 6-character id that is different for every take. For example: `lo_fi_beat_sa3_t1_120bpm_a3f9c2.wav`.

If a name is already taken in the stable folder, the plugin appends `_2`, `_3`, and so on.

Click Export WAV to save the selected take via a file chooser. After any export (WAV or MIDI) a `Saved to: <folder>` line and a Show in folder button appear and stay until the next export.

![Export area](images/LINK_export.png)

## MIDI export

Select a take and click Export MIDI. The files are written next to the take's WAV in its stable folder (no file chooser). The Collection footer lists the folder and the file names, and the `Saved to: <folder>` line under the export buttons (with its Show in folder button, the same as for Export WAV) names the folder and the files written.

**MIDI picker.** The small arrow button beside Export MIDI opens the MIDI picker, a card that sets what Export MIDI and the MIDI drag chip write. It holds these toggles (Per bar and Separate files are the starting choices, everything else starts lit):

- **Drums**: `<take name>_hits.mid`. One General MIDI drum note per detected hit (kick, snare, hats or perc).
- **Melody**: `<take name>_melody.mid`. Written only when the take is tonal (a pitch is held in more than 40 % of the take) and notes were found. Otherwise it is skipped, with the reason shown.
- **Chords**: `<take name>_chords.mid`. The chords found in the take, with the key. Skipped with a reason when no chord is found. The next button reads **Per bar** (one chord per bar, the default) or **Per beat** (a chord per beat); the label shows the current choice.
- **Tempo**: `<take name>_tempo.mid`. Written when the take has a tempo (measured, from the file name or from the host). It carries the tempo map and bar markers. A take with no tempo gets no tempo file and its hits are placed at 120 BPM.
- **Separate files / One file**: **Separate files** (the default) writes one file per part. **One file** writes a single multitrack file, `<take name>_multitrack.mid`, holding the picked parts.

When no part is picked, or the picked parts find nothing, nothing is written and the Collection footer says why (for example `MIDI export failed: nothing to export: pick a part in the MIDI picker`). After a good export the job line reads `Exported N MIDI files` and the footer lists any part that was skipped, with the reason.

**Note preview.** The picker also shows a small note view of what the current settings would write: one lane per part that has notes, time running left to right and pitch from bottom to top. It rebuilds when the picker opens, when you change a toggle, and when you select another take. It reads `Select a take to preview` with no take, `Building preview...` while it works, `No notes in the selected parts` when the parts hold no notes, and `Nothing selected to write` when every part is off. The preview is made from a temporary copy; nothing is written next to your take until you click Export MIDI.

The melody file and the drum (hits) file share one origin: the same downbeat lands on tick 0 or a whole bar in both, so dropped side by side they line up with each other and with the tempo file. A hit before the first downbeat (a pickup) moves that shared origin one bar earlier for all files.

When the take editor has a loop set, only hits and notes inside the loop are exported (else inside the crop), timed from its start. Warp markers carry into the tempo map.

**Quantize.** The Q box (Q Off, Q 1/16, Q 1/8; default Off) snaps exported hits and melody notes to the take's grid. The strength slider (0 to 100 %, default 100 %) sets how far each one moves toward the grid.

**MIDI drag chip.** The `MIDI` chip next to Export MIDI drags the selected take's MIDI files (the parts picked in the MIDI picker) into the DAW. If Export MIDI has not been run for that take, the chip builds the files first (it reads `...` meanwhile, then the job line reads `MIDI ready to drag`); drag again once it is ready. Files built for a drag go to a temporary folder, not next to the take.

**Drag to timeline note:** this uses the JUCE external drag API (`performExternalDragDropOfFiles`). It was included in the Ableton Live hand test on 2026-10-07 (per `docs/RELEASE_READINESS.md`). Reaper and Bitwig have not been tested by hand; sandboxed hosts (Logic Pro, Bitwig) may block the file drop.

---

## Presets and A / B

The header holds a preset box, Save, Del, and the A, B and A=B buttons. They cover the generate settings: caption, lyrics, Instrumental, BPM, duration, takes, seed (or Random), key, mode, backend and ACE model.

- A / B: two settings slots. Click B to store what is on screen in A and load B; click A to go back. A slot you have never used starts as a copy of the other. A=B (shown as B=A while B is active) copies the active slot into the other one. Both slots and the active letter are saved with the project.
- Presets: type a name in the box and press Save. Pick a name from the list to load it into the active slot. Del removes the preset named in the box. Names keep only letters, digits, spaces, '-' and '_', so a name cannot point outside the preset folder.
- Presets are XML files, one per preset, in the user app-data folder under `HOT-STEP LINK/Presets` (on Windows `%APPDATA%\HOT-STEP LINK\Presets`).

## Planned features (coming soon)

No panel is a COMING SOON placeholder at the moment.

## Standalone differences

In Standalone mode there is no host playhead:

- BPM and key fields are manual input fields (not read from a DAW).
- The transport is app-owned. Use the Play button to control audition.
- Source clips are loaded by drag-and-drop or the Drop WAV button; capture is not available.
- The queue is not saved: closing the Standalone ends it, as described under "Generation queue". Takes already downloaded stay in the stable folder.
- An audio device picker is available under the standard Standalone settings gear.

---

## Offline overlay

When the server is unreachable the overlay covers the plugin UI with the last error and a Retry button. Clicking Retry resets the backoff and attempts a heartbeat immediately. The plugin otherwise retries automatically with backoff: 1 s, 2 s, 4 s, capped at 5 s.

Jobs are not held back until the connection returns. While the overlay shows it covers the controls, so no new job can be started. A job that was added before the overlay appeared and has not been sent yet is still sent when its turn comes, whatever the pill says. If the server does not answer, that job ends as failed (with `connection failed`, or with a `Could not switch to ...` message when the job had to ask for a backend first) and is not sent again. Press Generate again once the pill is back online.

---

## Known limits

These items are not yet proven in practice. They are listed so you know what to expect and what to report.

- **Host testing.** Ableton Live was tested by hand on 2026-10-07 (scanning, loading, generating, drag to timeline). Reaper, Samplitude and Bitwig have not been tested by hand; basic host operations such as state save and restore and transport sync are unverified in those hosts.
- **Backend switch, 10 s timeout.** The 10 s wait that ends a switch attempt against a server that does not answer is not covered by any test. The test fake returns code 0 immediately; the actual wait has not been measured.
- **Backend switch, cancel in flight.** When Cancel is pressed while the switch POST is in flight, the plugin calls `cancel()` on the HTTP request. This path is not covered by any test, because the test fake does not create a real socket.
- **Backend switch, live server.** Checked against a live HOT-Step server on 2026-11-13 (LINK 0.5.21 standalone, four jobs with a switch between each: SA3, YuE2, ACE base, MiniMax-M3); every switch completed and every job finished. The `backend_mismatch` error from the generate facade has not been observed in a real session.
- **Effect of a switch on a running render.** When HOT-Step switches backends, any render already in progress on the server continues under the old backend (the switch frees that backend's memory once the job ends). The plugin does not know when that job ends; the effect on takes in progress is not known.
- **Drag to DAW timeline.** Drag to timeline uses the JUCE external drag API (`performExternalDragDropOfFiles`). Tested in Ableton Live on 2026-10-07; Reaper and Bitwig have not been tested by hand. Sandboxed hosts (Logic Pro, Bitwig) may block the file drop.


**Known issues in 0.5.27 beta** (full list in [KNOWN_ISSUES.md](KNOWN_ISSUES.md)):

- **Windows SmartScreen.** The Windows files are not code-signed; SmartScreen warns on first run.
- **Offbeat downbeat at 3:2.** A take whose tempo estimate is 3:2 off (for example 130 read as 88 bpm) may keep a downbeat off beat 1, which also shifts the bars in its MIDI export. This build finds the grid phase from the take's own onsets, so the downbeat no longer lands between beats; it can still land on the wrong beat of the bar. Only synthetic takes have been tried.
- **Fit tag and Fit to bars can use two tempos.** When the host stops sending a position, the fit tags keep the last host tempo while Fit to bars starts from the manual BPM. Set the manual BPM to the session tempo, or start the host transport once.
- **Only ACE-Step uses the reference track.** SA3, YuE2, MiniMax-M3 and HeartMuLa ignore the captured source; SETTINGS says so beside Mode / strength.
- **Select all in the Caption box.** Ctrl+A may not select all text in the Caption box in a host; double-click or drag to select, or use Shift+Home and Shift+End. Not settled without a host test.
- **DAW key shown as stars.** The DAW key field masks every character. The Show / Hide button beside it reveals the key on screen; it changes the display only.
- **Missing HeartMuLa weights.** The job line shows a plain message first, followed by the server's own error text. The server's real wording for missing weights has never been captured, so the match can miss it.
- **Recovered duplicates.** Switching between a pre-0.5.14 build and a newer one on the same take folders can leave two copies of a recovered take in `recovered_*`. Delete the duplicates by hand.
- **Mac.** The AU passes Apple's validation but has not been run in a host. Audition playback on Mac is untested. The Mac Standalone has not yet been launched in a recorded test.

Fixed since the 0.5.18 list: the clipped Q dropdown in the export row, the TAKES and QUEUE header counters, and per-take seeds (0.5.21: a fixed-seed multi-take job now shows `seed 11, 12, 13`).

See [docs/HOST_TEST.md](HOST_TEST.md) for the checklist that covers these items when first tested in a host.

---

## Troubleshooting

**Plugin shows offline immediately.** Confirm HOT-Step is running and the Node server is on port 3001 (or the configured port). Try `http://127.0.0.1:3001/api/health` in a browser; it should return `{ "ok": true }`. If you have a firewall or antivirus blocking loopback traffic to Node, add an exception.

**400 error on generate.** The request was rejected by the facade. Common causes:
- `lego` or `repaint` submitted without a source file. Set a source clip first.
- `repaint` submitted with an invalid region (start >= end, or end past the source length).
- `backend_mismatch`: the backend changed in HOT-Step between the plugin's switch and its job (someone picked another one in the HOT-Step window). Press Generate again.

**`Could not switch to ...`.** The plugin asked HOT-Step to make the chosen backend active and that did not work. `no answer`: HOT-Step did not reply within 10 s; check that it is running, then press Generate again. `has no ... backend`: this HOT-Step build does not have that backend; pick another backend or Auto. `HOT-Step is busy`: a job is running; wait for it to finish, then press Generate again. `HOT-Step refused`: HOT-Step said no for another reason; switch the backend in the HOT-Step window or pick Auto, then press Generate again. In all cases, other jobs waiting for the same backend are also cancelled with a reason shown on each card.

**Mode buttons greyed out.** HOT-Step reports no base model available (`non_turbo_available: false`). Only turbo models are loaded. Load a base (non-turbo) DiT model in HOT-Step to unlock `repaint` and `lego`.

**YuE2 clips are trimmed shorter than expected.** YuE2 ignores the requested duration and generates roughly 51 to 68 seconds. The facade trims to the requested length. If the YuE2 render is shorter than your requested duration (unusual), the clip is returned as-is without padding. This is expected behavior.

**SA3 returns one take even when Takes is set above 1.** SA3 does not support batched takes. The facade submits separate jobs internally and assembles them, but if only one completes before the others, the partial result contains one take. This is expected.

**Out-of-memory error on YuE2 with keep-models-loaded on.** See the VRAM note in the Backend section above.

---

## File locations

| File type | Location |
|---|---|
| Stable takes (persisted) | `Documents/MDMAchine/HOT-STEP LINK/takes/<session>/` |
| Temp session folder (active session) | `<system temp>/HOT-STEP_LINK/session_<date>_<time>_<6 characters>/` |
| DAW key | `<AppData>/HOT-Step/LINK.settings` |

Temp session folders from previous plugin instances are cleaned up shortly after startup if they are older than 24 hours, but only when the instance that made them is no longer running and every take in them is recorded as saved. Each instance holds a lock file (`owner.lock`) in its session folder while it runs; a folder whose lock is held is never cleaned up or recovered from by another instance, in the same host or in another program. An instance that could not create its lock file is left alone by the other instances in the same host, and it tries again to create the lock in the background. A folder from an older version of the plugin has no lock file: if it has a `hslink_unsaved.txt` list of unsaved takes, a newer instance recovers those takes into `recovered_<session>/` at once and then deletes only the list; without a list, the folder is not touched until its newest file is a day old. Each saved take gets a line in `saved.log` in its folder, and a folder that holds a take without such a line is not removed, whatever its age; if the stable folder stays unwritable, these folders stay until the takes are saved or you delete them yourself. The 24 hour cleanup follows the same keep rule as recovery: a folder holding a file it does not know, an unknown subfolder or a cut-short `.part` is left alone and named once in the log. A file of zero bytes is never treated as a take. When the plugin closes it deletes its own temp session folder, except when the folder still holds the only copy of a take: a take whose copy to the stable folder failed (the copy is retried in the background, but not at close), or a starred take with no stable copy.

---

## Test host results

Each row comes from a saved log or a recorded run, with the build it ran on and the date of the run.

| Format | Platform | Build | Check | Result | Date |
|---|---|---|---|---|---|
| VST3 | Windows | 0.5.20 (4c4f830) | Validator, strictness 5 | Passed (SUCCESS, 0 failures) | 2026-11-12 |
| All formats | Windows | 0.5.20 (4c4f830) | Unit test suite | ALL PASS, 0 failures | 2026-11-12 |
| VST3 | Windows | 0.5.20 | TestHost offline render | Pass-through, all level deltas 0.000 | 2026-11-12 |
| VST3 | macOS | 0.5.20 (universal) | TestHost 1.18.14 list params and offline render | 10 parameters, version 0.5.20, render rc 0 | 2026-11-12 |
| CLAP | macOS | 0.5.18 r2 | CLAP validator | 44 run: 33 passed, 0 failed, 11 skipped | 2026-11-11 |
| AU | macOS | 0.5.15 | Apple AU validation | Passed | 2026-11-10 |

No row is recorded yet for 0.5.21 to 0.5.24: the table stops at the last run that has a saved log. Apple AU validation has not been recorded since 0.5.15; the AU row is the last recorded run.
