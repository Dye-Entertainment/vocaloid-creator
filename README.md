# MyVoice – Vocaloid Creator Studio

MyVoice turns your own voice into a structured, reusable **voicebank** – the foundation of a
singing voice – without needing any audio-engineering knowledge. It also turns short vocal
samples into **retro RPG dialogue voices** ("text blips").

It runs as a desktop application and in the browser (WebAssembly), built on the
[EvoEngine](https://github.com/Dye-Entertainment/evogine) (`evogine/` submodule).

> **Privacy:** everything stays on your device. Recordings and voicebanks are stored locally
> (desktop: your data folder; browser: IndexedDB of the site). Nothing is uploaded. Exports are
> files you save yourself.

## Features

- **Main menu** – Create New Voicebank, Open Existing, Voicebank Manager, Retro Dialogue Studio,
  Settings, About.
- **Creation wizard** – name/creator, language and recording list, microphone test, quality preset.
- **Guided recording studio** – one sound at a time with a pronunciation guide, input meter and
  scope, keyboard shortcuts, and two modes:
  - *manual*: press Record (or Space); recording stops automatically after you finish speaking;
  - *hands-free*: voice-activity detection starts and stops each take and moves to the next sound.
- **Automatic checks for every take** – too quiet, clipping, background noise / SNR, cut-off start
  or end, too short/long, unstable pitch, and a heuristic pronunciation confidence (formant- and
  onset-based, per vowel). Only takes that reach adjustable thresholds (default: quality 80 %,
  pronunciation 60 %, no clipping/noise errors, not cut off) are saved automatically; anything
  below waits for you to listen and accept or retry (hands-free mode retries unusable takes by
  itself). Problems are explained in plain language with a suggestion.
- **Non-destructive processing** – raw recordings are never modified. Every take keeps a raw and a
  processed WAV. Processing (DC removal, high-pass, adaptive spectral noise reduction, click repair,
  silence trim, loudness normalisation to LUFS, peak limiting, optional compression, de-esser,
  low-pass and fades) can be previewed A/B and re-run from the raw file at any time.
- **Voicebank format** – `voicebank.json` with language, phoneme set, audio format, voice range,
  per-take metadata (quality, pitch contour, processing log) and UTAU-style timing (offset,
  consonant, preutterance, overlap, cutoff, plus a loopable sustain region). See
  [docs/voicebank_format.md](docs/voicebank_format.md).
- **Voicebank manager and editor** – rename, duplicate, delete (with confirmation), import/export
  ZIP; pick the take used for synthesis, approve/reject, drag timing markers, reprocess.
- **Export** – complete voicebank ZIP (re-importable, with `oto.ini` + `character.txt` for UTAU-style
  tools), processed samples only, or `oto.ini` only.
- **Voice preview (experimental)** – two modes:
  - *Sing*: lyrics → automatic melody or a text score, rendered with TD-PSOLA pitch shifting,
    vowel looping, vibrato and portamento.
  - *Speak*: type a sentence (romanised syllables, e.g. `konnichiwa! kore wa watashi no koe.`)
    and hear it spoken at your natural pitch with a simple intonation model: declination over a
    phrase, falling statements, rising questions (`?`), livelier exclamations (`!`), pauses for
    punctuation and short stops for doubled consonants. Speed, pitch, expressiveness and pause
    length are adjustable.
  - Both modes show which sounds are recorded and how to type them (English syllables can be
    typed as they read, e.g. `see`, `hah`, `too`), and the example text only uses recorded sounds.

  Both are previews for checking samples, not a finished singing or text-to-speech synthesiser.
- **Retro Dialogue Studio** – record a syllable (or reuse a voicebank take) and turn it into
  dialogue blips: 13 presets (Classic RPG, Indie monotone/“Undertale-inspired”, Retro 8-bit,
  Retro 16-bit, Cute, Deep monster, Robotic, High-pitched, Glitch, Cartoon, Electronic, Soft,
  Aggressive), pitch/speed/length/envelope/bit-crush/sample-rate/distortion/filter/tremolo/ring-mod
  and chip-synth layers, per-letter randomisation, vowel/consonant variation, punctuation pauses,
  a live typewriter preview, saved variations, character profiles and exports (single blip WAV,
  dialogue line WAV, blip collections, a ZIP with a game-engine-neutral `game_config.json`).
  All sounds are synthesised from *your* recording; no game audio is bundled or imitated.

## Building

Requirements: CMake ≥ 3.28, Ninja, Clang (desktop) and [emsdk](https://emscripten.org) (web).
On Linux the desktop build needs the usual SDL3 development packages (X11/Wayland, ALSA/PulseAudio).

```sh
make submodules   # evogine + the engine submodules MyVoice uses (needs access to evogine)
make linux        # desktop build into build-linux/ (builds evogine's evogen tool once)
make run          # start the desktop app
make test         # core unit tests (CMake build)
make test-core    # same tests without the engine (no SDL/OpenGL needed)
make web          # WebAssembly build into build-web/ (EMSDK=~/emsdk by default)
make pages        # package the web build into site/
make serve        # serve site/ on http://localhost:8000/
```

Desktop data lives in `$XDG_DATA_HOME/MyVoice` (default `~/.local/share/MyVoice`); override with
`MYVOICE_DATA_DIR=/some/folder`. Exports go to `~/Downloads/MyVoice` (or `<data>/Exports`).
For UI checks, `MYVOICE_START_SCREEN="Retro Dialogue Studio"` opens a screen directly (desktop only).

Custom recording lists: drop a phoneme-set JSON file into `<data>/PhonemeSets/`
(format: [docs/phoneme_sets.md](docs/phoneme_sets.md)).

## Web version and GitHub Pages

`.github/workflows/pages.yml` runs the core tests, builds the WebAssembly version, validates the
site and publishes it to the **`gh-pages`** branch on every push to `main` (pull requests only
build). The branch is created by the first successful run.

One-time repository setup:

1. **Secret `EVOGINE_SSH_KEY`** – a private SSH deploy key with read access to the evogine
   repository (the submodule is private). Settings → Secrets and variables → Actions.
2. **Pages source** – after the first deploy: Settings → Pages → Build and deployment →
   *Deploy from a branch* → `gh-pages` / `/ (root)`.

The site uses relative paths only, so it works from `https://<user>.github.io/<repo>/`.
Browser notes:

- The microphone needs a secure context (HTTPS or `localhost`) and permission; browsers only allow
  audio after a click, which the studio asks for.
- Browsers do not let pages pick a specific microphone through this API path; the system default
  input is used (choose it in the browser/OS settings).
- GitHub Pages cannot send the COOP/COEP headers that WebAssembly threads need, so heavy work
  (processing, rendering) runs on the main thread between frames – the UI shows a busy indicator.
- Browser storage can be cleared by the browser; export voicebanks you care about. In private
  windows storage may be unavailable – the app then warns and keeps data in memory only.

## Project layout

```
src/core/       engine-independent DSP, analysis, phoneme sets, voicebank model/storage,
                dialogue synthesis, singing preview, settings, ZIP/WAV I/O (unit tested)
src/audio/      live capture/playback on miniaudio (EvoEngine's audio backend)
src/app/        application, UI theme/widgets and the screens (Dear ImGui)
src/platform/   data paths, browser persistence (IDBFS), downloads and file import
resources/      font and bundled phoneme sets
web/shell.html  page shell for the WebAssembly build
tools/          site packaging
tests/          core unit tests
docs/           architecture, voicebank format, phoneme sets
```

See [docs/architecture.md](docs/architecture.md) and [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md).

## Licences

MyVoice code: see the repository licence. Roboto font: Apache 2.0. Third-party libraries come from
evogine's `thirdparty/` (Dear ImGui – MIT, miniaudio – public domain/MIT-0, nlohmann/json – MIT,
SDL3 – zlib).
