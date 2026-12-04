# MyVoice voicebank format (v1)

A voicebank is a plain folder. Everything is readable without MyVoice: JSON metadata and WAV audio.

```
<Voicebanks>/<folder>/
  voicebank.json              bank metadata (written atomically; previous version kept as .bak)
  recordings/raw/             untouched microphone takes, 32-bit float WAV, never modified
  recordings/processed/       cleaned samples used for synthesis, at the bank's rate/bit depth
  metadata/                   one JSON per take: analysis, processing log, pitch contour
  previews/                   rendered previews (may be empty)
```

File names: `<phoneme-id>__<take-id>.wav` / `.json`. If `voicebank.json` is lost or damaged,
MyVoice falls back to `voicebank.json.bak` and re-attaches raw takes it finds in
`recordings/raw/` (the "recovered" badge in the manager).

## voicebank.json

```jsonc
{
  "format": "myvoice-voicebank",
  "formatVersion": 1,
  "id": "vb_…", "name": "My Voice", "creator": "…", "description": "…",
  "language": "ja",
  "createdAt": "2026-12-04T03:08:18Z", "modifiedAt": "…",
  "audio": { "sampleRate": 48000, "bitDepth": 24, "channels": 1 },
  "recording": { "inputDevice": "", "qualityPreset": "high" },   // standard | high | studio
  "voice": { "medianPitchHz": 190.0, "minPitchHz": 180.2, "maxPitchHz": 205.7 },
  "processing": { …default ProcessingSettings for new takes… },
  "phonemeSet": { …embedded copy of the recording list, see phoneme_sets.md… },
  "phonemes": {
    "ka": {
      "display": "KA", "consonant": "k", "vowel": "a", "consonantClass": "plosive",
      "kind": "cv", "group": "K row", "language": "ja",
      "status": "approved",                 // missing | needs_review | approved
      "selectedTake": "t…",                 // take used for synthesis/exports
      "takes": [ { …SampleTake… } ]
    }
  },
  "synthesis": { "expressions": ["normal"], "notes": "…" }
}
```

The phoneme set is embedded so a bank stays complete even if the bundled lists change.

### SampleTake

| Field | Meaning |
| --- | --- |
| `id`, `variation` | unique take id, 1-based take number for the phoneme |
| `rawFile`, `processedFile`, `metadataFile` | paths relative to the bank folder |
| `recordedAt`, `processedAt` | ISO-8601 UTC |
| `sampleRate`, `rawSampleRate`, `durationSeconds` | processed rate, capture rate, processed length |
| `peakDb`, `rmsDb`, `loudnessLufs`, `noiseFloorDb`, `snrDb` | measurements of the processed take |
| `meanPitchHz` | median F0 of the voiced part |
| `qualityScore` (0–100), `verdict` | automatic assessment (`accepted`, `needs_review`, `rejected`) |
| `pronunciationConfidence` (0–1) | heuristic vowel/consonant match |
| `issues` | human-readable problems found |
| `approval` | `pending`, `auto`, `manual`, `rejected` |
| `expression` | `normal` (reserved for soft/power/… recordings) |
| `processing` | the exact settings used to produce `processedFile` |
| `timing` | synthesis timing, see below |
| `notes` | user notes |

### Timing (milliseconds from the start of the processed file)

| Field | Meaning | oto.ini |
| --- | --- | --- |
| `offsetMs` | where the sound starts | offset |
| `consonantEndMs` | end of the consonant burst/frication | – |
| `vowelStartMs` | vowel onset – aligned to the note start | preutterance (= vowel − offset) |
| `sustainStartMs` / `sustainEndMs` | stable vowel region, looped to fill long notes | consonant (= sustainStart − offset) |
| `endMs` | end of usable audio | cutoff (negative: end − offset) |
| `overlapMs` | cross-fade with the previous note | overlap |
| `manual` | `true` once edited in the editor (re-estimation no longer overwrites it) | – |

### metadata/<take>.json

Raw and processed quality reports, the list of processing steps that were applied, and the pitch
contour: `"pitchContour": { "columns": ["timeSeconds", "frequencyHz", "confidence"], "frames": [[0.12, 190.2, 0.93], …] }`
(10 ms hop, frequency 0 when unvoiced).

## Export ZIP

`<name>_voicebank.zip` contains one top-level folder with the structure above plus:

- `recordings/processed/oto.ini` and `character.txt` – UTAU-compatible configuration for tools
  that read CV banks;
- `README.txt`.

Import accepts that ZIP (paths with `..` or absolute paths are rejected); an imported bank gets a
unique folder name if one with the same name exists.

## Compatibility rules

- Readers must ignore unknown fields; writers keep `formatVersion` at 1 while changes are additive.
- Raw takes are the source of truth. Processed files can always be regenerated from them.
