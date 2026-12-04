# Architecture

```
            ┌─────────────────────────── src/app ───────────────────────────┐
            │ StudioApplication  (engine init, frame loop, sidebar layout)  │
            │ screens_*.cpp      (Home/Wizard/Manager/Recording/Processing/ │
            │                     Editor/Singing/Dialogue/Export/Settings)  │
            │ ui.cpp             (theme + widgets)   jobs.cpp (JobQueue)    │
            └───────┬──────────────────────┬──────────────────────┬─────────┘
                    │                      │                      │
     src/audio/AudioEngine        src/platform              src/core (no engine dependency)
     miniaudio capture/playback   data paths, IDBFS,        DSP · analysis · processing
     meters, scope, preroll,      downloads, file import    phoneme sets · voicebank + store
     device-loss detection                                  dialogue · singing · ZIP/WAV
                    │
             EvoEngine (evogine/): SDL3 window manager, OpenGL context, logging,
             miniaudio backend, resource paths; Dear ImGui from evogine/thirdparty
```

## Principles

- **The core is engine-independent and unit tested.** Everything that touches audio data lives in
  `src/core` and is exercised by `tests/core_tests.cpp` (synthetic voices with known pitch and
  formants). The UI only orchestrates.
- **Raw audio is immutable.** Recording writes the raw take first; processing always reads the raw
  file and writes a new processed file (`PrepareTake` → `CommitTake`, `PrepareReprocess` →
  `CommitReprocess`).
- **Crash safety.** JSON and WAV writes go through `WriteFileAtomic` (`.tmp` + rename, `.bak` of
  the previous version). The bank is saved after every accepted take. Loading falls back to the
  backup and re-attaches orphaned raw takes.
- **UI thread owns state.** Heavy work runs in `JobQueue` jobs that receive copies and return a
  completion closure executed on the UI thread. On the web (no threads on GitHub Pages) jobs run
  between frames.

## Recording pipeline

1. `AudioEngine` captures 48 kHz mono float into a lock-free ring buffer; `Update()` drains it on
   the UI thread into meters, the scope, a 0.3 s pre-roll and the active recording.
2. `UpdateRecording` runs the state machine: countdown → waiting for voice (adaptive VAD; in
   hands-free mode the pre-roll keeps the onset) → recording → auto-stop after trailing silence or
   the maximum length → processing job → review.
3. `PrepareTake` analyses the raw take (`AnalyzeRecording`: levels, LUFS, noise floor/SNR,
   clipping, cut-offs, pitch via YIN, VAD segments), processes it (`ProcessRecording`, adaptive
   strengths from the analysis), re-analyses the result, runs `CheckPronunciation` and estimates
   timing (`EstimateTiming`).
4. `DecideAutoSave` compares the report with the user's thresholds (quality score and
   pronunciation confidence; errors and cut-offs never pass). Passing takes are committed and
   approved without a click; others are shown with the reason and can be retried or kept (in
   hands-free mode rejected takes are retried automatically).

## Processing chain (`processing.cpp`)

DC removal → high-pass (Butterworth) → spectral-gating noise reduction (STFT, noise profile from
the quietest frames) → click repair (cubic-Hermite interpolation of detected impulses) → silence
trim with padding → optional compression → optional de-esser → optional low-pass → loudness
normalisation (BS.1770 K-weighted) → peak limiting → fades → resampling (windowed sinc) to the
bank rate. Each step can be toggled; presets: automatic, gentle, noisy room, studio, broadcast.

## Singing synthesis boundary

The singing preview (`singing.h`) is intentionally behind two small interfaces:

- `SampleProvider` – phoneme id → audio + `SampleTiming` + pitch contour (from the voicebank);
- `RenderSinging(notes, settings, provider, rate)` – notes in, audio out.

The speaking preview (`speech.h`) sits on the same boundary: `PlanSpeech(text, set, expressiveness)`
turns a sentence into syllables with durations, pauses and an intonation contour (in semitones
relative to the speaker's natural pitch), and `RenderSpeech(plan, settings, base_hz, provider, rate)`
renders it. Both renderers share `RenderSyllable` (consonant copy + TD-PSOLA vowel with a pitch
function), so an improved syllable renderer benefits both modes.

A real synthesis engine (vocoder-based, concatenative with spectral smoothing, or neural) can
replace `RenderSinging`/`RenderSpeech` without touching recording, storage or the UI. The voicebank already stores
what such engines need: per-take timing (UTAU semantics), pitch contours, voice range and an
`expression` slot for multi-expression banks.

## Retro Dialogue Studio

`PrepareDialogueSample` cleans the source; `RenderBlip` applies, in order: sample window and speed,
pitch shift (resampling), envelope, sample-and-hold decimation and bit reduction, carrier layer
(square/triangle at the detected voice pitch), ring modulation, tremolo, filter, saturation/
distortion, volume and pan. `RenderDialogue` walks the UTF-8 text like a typewriter and emits
events used by the live preview. Profiles (`dialogue_profile.h`) keep the original and processed
sample, settings and saved variations in their own folder.

## Web specifics

- GL ES 3.0 via emscripten; the canvas follows the window size.
- Persistence: IDBFS mounted at `/persist`, populated before storage initialises (with a 4 s
  timeout fallback to in-memory storage), synced after saves (debounced).
- Exports trigger browser downloads; imports use a hidden file input, the file is written to
  MEMFS and handed to C++ through `myvoice_on_file_imported`.
- Microphone: miniaudio's Web Audio backend (`getUserMedia`), started after a user gesture.
