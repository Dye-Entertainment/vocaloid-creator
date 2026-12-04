# Development status

Last updated: 2026-12-04 (VC-1).

## Done

| Area | State | Notes |
| --- | --- | --- |
| Build: desktop (Linux, Clang) | ✅ | `make linux`; evogen built automatically once |
| Build: WebAssembly | ✅ | `make web` / `make pages`; loads and runs in headless Chromium |
| CI → `gh-pages` | ✅ written, ⏳ untested on GitHub | needs `EVOGINE_SSH_KEY` secret and the Pages source set once |
| Core unit tests | ✅ 861 checks | WAV, FFT, DSP, analysis, processing, ZIP, voicebank lifecycle and recovery, dialogue, profiles, singing, speaking, settings |
| Main menu, sidebar navigation, dark theme | ✅ | |
| Creation wizard (6 steps) | ✅ | |
| Recording studio (manual + hands-free, VAD, auto-stop, review, shortcuts) | ✅ | smoke-tested without a real microphone (see below) |
| Automatic quality checks + pronunciation confidence | ✅ | pronunciation is a heuristic, see limitations |
| Non-destructive processing, presets, A/B preview, reprocess all | ✅ | |
| Voicebank format v1, atomic saves, `.bak` + orphan-take recovery | ✅ | docs/voicebank_format.md |
| Manager (rename, duplicate, delete, import, export) | ✅ | |
| Editor (takes, approve, timing markers, reprocess) | ✅ | |
| Export (bank ZIP with oto.ini/character.txt, samples ZIP, oto.ini) | ✅ | |
| Voice preview: Sing + Speak modes (EXPERIMENTAL) | ✅ | TD-PSOLA concatenation; Speak adds a sentence input and an intonation model |
| Retro Dialogue Studio (13 presets, all controls, typewriter preview, profiles, variations, exports) | ✅ | |
| Browser persistence (IDBFS) with timeout fallback | ✅ | |

## Verification performed

- `make test` / `make test-core`: 836 checks, 0 failures.
- Desktop app started under Xvfb with a seeded voicebank; every screen rendered without errors
  (Home, Wizard, Manager, Recording, Processing, Editor, Singing, Dialogue, Export, Settings, About).
- Web build served locally and driven through the Chrome DevTools protocol: loads, hides the
  loading overlay, renders the home screen and navigates on click; no console errors.
- **Not** verified: recording with a real microphone (the build machine has none), the GitHub
  Actions run itself, Windows/macOS builds.

## Known limitations

- Pronunciation confidence is heuristic (vowel formants with speaker normalisation + consonant
  onset cues); it catches wrong vowels and missing consonants, not subtle accents. It never blocks
  saving – a low score only asks for review.
- Singing preview is concatenative and sounds robotic; it exists to audition samples and to
  exercise the synthesis interfaces.
- Web: default microphone only; no worker threads (processing runs between frames, so long
  "apply to all" jobs make the UI step); storage can be evicted by the browser.
- Emscripten builds without C++ exceptions: a voicebank/profile/settings JSON with *wrong value
  types* (not merely missing fields) aborts the page in the browser. Desktop builds report it as a
  load error (`GuardJsonRead`). Files written by MyVoice never have this problem; it only matters
  for hand-edited or foreign files.
- Declicking can flag very creaky/pulsed voices as clicks (seen on synthetic pulse trains); it is
  conservative and can be disabled per bank.
- Only Linux was built locally; Windows/macOS need testing (code is portable, no OS APIs except
  `xdg-open`/`open`/`explorer` for "Show in folder").

## TODO

- [ ] Run the Pages workflow on GitHub once the secret is configured; confirm the live URL.
- [ ] Test real recording sessions on desktop and in Chrome/Firefox/Safari (permission flow,
      device loss, hands-free pacing).
- [ ] Windows and macOS builds (toolchains from evogine) and a packaged desktop release.
- [ ] VCV / CVVC and English arpabet recording lists; multi-pitch and expression (soft/power)
      recordings – the format already stores `expression` per take.
- [ ] Undo for timing edits; zoomable waveform; spectrogram view.
- [ ] Batch import of existing WAV folders / UTAU banks (oto.ini parsing).
- [ ] Replace the singing preview with a real synthesis engine behind `SampleProvider` /
      `RenderSinging` (e.g. WORLD-style vocoder or neural model), plus a piano-roll editor and
      MIDI/UST import.
- [ ] Better pronunciation assessment (MFCC/DTW against the speaker's own reference vowels or a
      small on-device model).
- [ ] Optional web worker build with COOP/COEP (service-worker shim) for background processing.
- [ ] Dialogue Studio: per-character emotion presets, export to engine-specific formats (Godot,
      Unity, Ren'Py snippets) generated from `game_config.json`.
- [ ] Localisation of the UI.
