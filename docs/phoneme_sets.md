# Phoneme sets (recording lists)

A phoneme set is the list of sounds a voicebank needs, with guidance for each one.

Built in (`src/core/phoneme_set.cpp`):

| id | Language | Sounds |
| --- | --- | --- |
| `ja-cv-basic` | Japanese | 5 vowels, plain CV syllables, moraic N (46) |
| `ja-cv-extended` | Japanese | basic + voiced (G/Z/D/B), P and palatalised (KYA…) syllables |
| `en-cv-basic` | English | starter CV list with English vowels |
| `es-cv-basic` | Spanish | 5 vowels and CV syllables |

Bundled files: `resources/phonemes/*.json` (e.g. `quick-start.json`, five vowels only).
Custom sets: put JSON files in `<data>/PhonemeSets/` – they appear in the wizard.

## JSON format

```json
{
  "id": "my-set",
  "name": "My list",
  "language": "ja",
  "languageName": "Japanese",
  "description": "Shown in the wizard.",
  "vowels": [ { "vowel": "a", "f1": 780, "f2": 1300 } ],
  "entries": [
    {
      "id": "ka",
      "display": "KA",
      "native": "か",
      "consonant": "k",
      "vowel": "a",
      "kind": "cv",
      "consonantClass": "plosive",
      "group": "K row",
      "guide": "Short 'k', then an open 'ah'.",
      "example": "'ca' in 'car'"
    }
  ]
}
```

- `id` must be unique in the set and file-name safe; it is the alias in `oto.ini` and the lyric
  used by the singing preview.
- `kind`: `vowel`, `cv`, `consonant` (e.g. the moraic N) or `phrase`.
- `consonantClass` drives the onset check of the pronunciation heuristic: `none`, `plosive`,
  `fricative`, `affricate`, `nasal`, `approximant`.
- `vowels` gives typical adult F1/F2 targets (Hz) per vowel. Pronunciation confidence compares the
  take's measured formants with these, normalised to the speaker. Without targets for a vowel the
  check is skipped for it.
