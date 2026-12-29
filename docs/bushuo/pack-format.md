# 不说 pack format v1

This is the M2 host format for design revision 2. The packaged candidate is for technical and editorial review. An editorial status is a declaration, not a digital signature.

## Build and verify

From the repository root with Python 3.10 or newer:

```sh
python3 -B -m unittest discover -s test/bushuo -v
python3 -B tools/bushuo/pack.py build tools/bushuo/candidate ./bushuo-output
python3 -B tools/bushuo/pack.py validate ./bushuo-output
```

Choose an output directory that does not exist. The output directory represents `/bushuo` on SD. Build and validation use the pinned host ledger `tools/bushuo/pack-history.json` by default. Ordinary validation reports `"verification": "host"`. Release validation uses `validate --require-reviewed` and reports `"verification": "release"` on success. It requires an approved revision with the exact manifest SHA-256 and claims recorded in the pinned history. The current candidate fails this check.

## Files and addressing

The source directory contains `pack.json`, `vocabulary.jsonl`, `examples.jsonl`, `attribution.jsonl`, two `fonts/*.cpfont` faces and the notices under `licenses/`. The builder derives all sizes, hashes, counts and indexes. The generated tree is:

```text
active.json
packs/<pack_id>/<revision>/manifest.json
packs/<pack_id>/<revision>/vocabulary.jsonl
packs/<pack_id>/<revision>/vocabulary.idx
packs/<pack_id>/<revision>/examples.jsonl
packs/<pack_id>/<revision>/examples.idx
packs/<pack_id>/<revision>/attribution.jsonl
packs/<pack_id>/<revision>/fonts/{card,body}.cpfont
packs/<pack_id>/<revision>/licenses/<checked basename>
```

`active.json` has `pack_id`, `revision` and `manifest_sha256`. The manifest repeats the identity and includes `schema_version: 1`, `requires_engine_schema: 1`, `progress_namespace`, `language: zh-Hans`, `coverage_claim: curated-prototype`, `editorial_status`, `title`, `counts`, `files`, `fonts` and `licenses`. Asset descriptors contain exact relative `path`, byte count `bytes` and lowercase hex `sha256`. Font descriptors also name the `point_size` and `source_ref`. License descriptors name their `id`. Source `pack.json` supplies `font_source_ref` and a license-ID-to-path map in place of those generated descriptors. Every declared asset is checked against its expected location. Path components use an ASCII allowlist and reject trailing dots, spaces, reserved DOS device names even with extensions, and case-insensitive asset collisions. A recorded pack revision is immutable. The hashes establish consistency and detect damage.

Each JSONL record is one UTF-8 object terminated by LF. BOM, CRLF, padded records, duplicate keys, non-JSON numeric constants, invalid UTF-8, control characters and non-NFC string values are rejected. Structural fields are closed in schema v1.

Each index has an unpadded 44-byte header followed by 24-byte rows:

| Field | Encoding |
|---|---|
| Magic | ASCII `BSHIDX01`, 8 bytes |
| Count | Unsigned little-endian 32-bit |
| Source SHA-256 | 32 raw bytes, over the entire corresponding JSONL file including LF |
| Each row | 16 raw ID bytes, little-endian u32 byte offset, little-endian u32 byte length |

The row offset is relative to the start of the JSONL file. Its length excludes LF. Rows keep editorial order. Validation reconstructs the exact index and requires byte equality. This rejects stale hashes, duplicated or reordered ID rows, padding, overlap, out-of-bounds extents, and miscounted multibyte text.

## Record types

IDs are 32 lowercase hex digits encoding immutable 128-bit values. The pack namespace scopes learning progress. Vocabulary, example, lexeme and sense IDs must not collide across those roles. A lexeme groups one exact written form. A sense belongs to a lexeme. A vocabulary item identifies one written form, sense and taught reading. Example IDs in this candidate are assigned from the stable corpus sentence ID.

- **Vocabulary** has `id`, `lexeme_id`, `sense_id`, `hanzi`, `character_codepoints`, `meaning_en`, `example_ids`, `source_refs`, `review`, and the pinyin fields below. Scalar values in `character_codepoints` must exactly match `hanzi` in order. An optional `grammar_note` has `text`, its own `source_refs` and `review`.
- **Example** has `id`, `hanzi`, `translation_en`, `vocabulary_ids`, `source_refs`, `review` and the same pinyin fields. Crosslinks must be symmetric. The sentence and its translation have separate source records.
- **Pinyin** uses `pinyin_display`, `pinyin_suffix` and `pinyin_syllables`. Each syllable contains an unaccented standard `base` (including literal `ü` where required), `tone` in 1–5, booleans `erhua` and `capitalized`, a zero-based half-open Hanzi-scalar span `start` to `end`, and the separator `before`. Use one space at a word boundary and U+2019 before a joined vowel-initial syllable. A numeral after ordinal 第 takes an ASCII hyphen. Ordinal numerals 11–99 join internally, for example `dì-èrshí` and `dì-shí’èr`. The validator permits a hyphen in `yī-èr` for standalone approximate 一二. Other vowel-initial boundaries continue to require a space or U+2019. Consonant-initial syllables outside those rules retain the existing joined, space and ASCII hyphen choices. U+3007 〇 is accepted as ideographic zero with citation reading `líng` and requires glyph coverage in each face that uses it. Supported Chinese punctuation maps to ASCII and the suffix represents trailing punctuation. Every Hanzi must have a span. A rhotacized syllable has a two-scalar span ending in 儿 and displays attached `r`. Standalone 儿 has its own syllable. Tone 5 has no tone mark. The validator rebuilds the complete display string and checks it exactly after NFC validation. Human review determines whether the selected readings and segmentation are appropriate. See [GB/T 16159–2012, §§6.1.5.1–6.1.5.6](https://www.moe.gov.cn/ewebeditor/uploadfile/2015/01/13/20150113091717604.pdf).
- **Review** has `status`, `reviewer`, `date` and `content_revision`. Candidate rows use null reviewer and date. Approved rows require a real independent reviewer, a calendar date, and the current revision. The tool checks those fields for consistency. Editorial sign-off is external.
- **Attribution** has `id`, `kind`, `source_url`, `source_identifier`, `source_version`, `author`, `license`, `modifications` and `affected_ids`. The validator checks that source references are complete and agree with the affected IDs and bundled notices. The derived pinyin in the candidate has separate CC-CEDICT provenance from the Tatoeba sentence pair.

The caps are 512 vocabulary entries, 64 examples, 8 KiB manifest, 2 KiB per JSONL record, 1 MiB vocabulary, 128 KiB each for examples and attribution, 1 MiB per face, eight license files of up to **32 KiB each**, six JSON container levels and 127 bytes per full SD path. Vocabulary is capped at 12 Hanzi scalars, 160 UTF-8 bytes of pinyin, 256 bytes of meaning, and 768 bytes of grammar note. Multiple future collections can reuse the format with separate namespaces and an explicit active selection. The 1,024 retained progress identities are a progress-store limit for the subsequent milestone.

## Host history and revision workflow

The one authoritative ledger is the version-controlled `tools/bushuo/pack-history.json`, outside the SD tree. Its JSON schema version is 1. Each revision entry stores pack ID, revision, progress namespace, editorial status, exact manifest SHA-256, and four ID-to-fingerprint maps under `claims`. It retains claims for removed items and superseded revisions. A pack keeps its namespace. A namespace belongs to one pack. IDs stay in their original pack and role. Changed manifests require a new revision, and duplicate revisions are refused on insertion. Identical registered bytes can be validated again.

Fingerprints are SHA-256 of compact, sorted-key UTF-8 JSON with a final LF. Lexemes claim the written Hanzi. Senses claim the lexeme ID and NFC gloss. Vocabulary claims bind the lexeme ID, sense ID, written Hanzi and ordered syllable tuples `[base, tone, erhua, start, end]`. Examples claim their exact Hanzi. Capitalization and separators are display details. A reintroduction of an existing item uses its original IDs. A changed taught meaning requires new sense and vocabulary IDs. A changed taught pronunciation requires a new vocabulary ID. An unchanged sense may be shared by items with distinct readings.

### Reviewed gloss corrections

A spelling, punctuation or wording correction to an English gloss may preserve the sense and vocabulary IDs when a qualified independent reviewer confirms the same taught meaning. An optional `corrections` array on the target history entry records the review. Each record holds:

| Field | What it records |
|---|---|
| `item_id`, `lexeme_id`, `sense_id` | IDs already used by the recorded item and reused by the target item |
| `hanzi`, `reading` | Exact common written form and ordered reading tuples from the vocabulary claim |
| `old_meaning_en`, `new_meaning_en` | Exact previous and replacement glosses |
| `from_revision`, `revision` | Applicable prior revision and the distinct revision carrying the correction |
| `review` | `decision: "same-taught-sense"`, reviewer name, ISO date and a durable evidence reference that the owner can inspect |

The checker recomputes both gloss claims and checks the item claim at each revision. It rejects a correction with a stale source, different written form or reading, unmatched glosses, or missing review fields. The reviewer establishes equivalence from the source and the old and new wording. The owner verifies the review evidence before pinning an append. A supplied decision string alone has no authority.

Candidate revisions remain in the audit history. A candidate can propose a correction against the latest candidate claim. The next approved revision for a previously approved sense must compare with the last approved claim, even if an intervening candidate used the new wording. A first approval may compare with the latest candidate claim. This protects stable IDs without allowing draft changes to override the approved baseline. Approving a pack for release validation is separate from publishing it.

### Checkpoints and release validation

The validator source contains an ordered list of owner-approved checkpoints. Each pins the length and SHA-256 of an ordered prefix of the revision array, encoded as for fingerprints above. The M2-A checkpoint pins two unpublished candidate revisions. Its prefix SHA-256 is `ee66196114d28cc3e865dcb3f35d53edee00a6a59a97058ff182dd6ad41883e2`. The checked-in ledger file SHA-256 is `6e104d59e87b6367062464991a382ba7112a4572eea390bae63237b03e7fe05f`. The old 0.1.0 claims remain reserved even though its superseded ordinal spelling fails current pack validation.

Use the following workflow to propose a new ledger revision. When a reviewed gloss correction is needed, add `--corrections ./corrections.json` to both `build` and `history-record`. That file contains just the correction array.

```sh
python3 -B tools/bushuo/pack.py history-record ./bushuo-output ./proposed-pack-history.json
python3 -B tools/bushuo/pack.py history-check-append ./proposed-pack-history.json
python3 -B tools/bushuo/pack.py validate ./bushuo-output --history ./proposed-pack-history.json
```

`history-record` writes a new proposal file and leaves its input ledger intact. Run `history-check-append` from the previous owner-approved checkout. It validates all retained prefixes and prints the proposed new count and digest. It reports `"verification": "proposal-only"`. For an accepted append, record the owner approval and evidence reference in the enclosing review or commit record, append the new revision entries to the canonical file and add the new pin to the checker. Retain every earlier pin. The release operator must select the exact separately approved source commit and confirm its checkout is clean before running the release validator. That commit supplies the trusted checker and ledger. Tooling from an unapproved or dirty checkout cannot establish release authority.

`validate --require-reviewed` loads the ledger adjacent to its own source, checks every pinned prefix and requires the exact pinned head. It rejects a missing, truncated, rewritten or extended ledger and refuses both `--history` and `--previous`. For host work, `--history` can select a disposable history and `--previous` can add predecessor checks. Those options supply development evidence only.

## Bitmap evidence

The validator reads the actual CrossPoint v4 regular-only two-bit glyph tables. It checks interval and bitmap bounds, slot continuity, visible ink or a valid space advance, and coverage in the intended card/body faces. Card and body target 32 and 16 points at 150 DPI. The converter reuses CrossPoint's rasterizer and strips kerning and ligature tables from its serialized subset. The v4 header does not encode point size, so the generation command and source checksum supply that provenance. The validator does not measure panel legibility or validate the future UI's scan passes.

To reproduce the subset, obtain the exact external font and check its SHA-256 from the ledger. In a fresh copy of the candidate source without its `fonts/` directory, run `python3 -B tools/bushuo/build_fonts.py <source-copy> <font.otf> <sha256>`. Generation used Python 3.14.7, fontTools 4.54.1, freetype-py 2.5.1 and FreeType 2.13.2. The normal pack build and validation use the included subsets and need only Python's standard library.

## Deferred firmware acceptance at M4

| Area | Required behavior and evidence |
|---|---|
| Candidate gate | A `-RC` build may open an integrity-verified candidate for local review. Its entry and About views must show **CANDIDATE / NOT EDITORIALLY APPROVED**. Release packaging requires an editorially approved and ledger-registered manifest. The runtime accepts only the pack pinned in `CandidatePin.h`. While that pin is a candidate, the version ends in `-RC`, so the release workflow refuses the image. Other release targets have no 不说 code. |
| About text | Show fixed translated labels, the revision, counts, editorial status, the license names and where the credits are. The accepted app does not show the pack title or full license paths. Verify every displayed scalar in its actual resolved face, including empty/error layouts and translated chrome. Full attribution records and legal code remain available through the identified SD files. The firmware displays neither arbitrary attribution fields nor HTML legal code. Any expansion of About strings requires a new coverage check and must keep the four-font, 512-scan-entry screen limits. |
| C++ font loader | Check manifest length and hash for both fonts before registration and stream license hashing with a bounded buffer under the new 32 KiB cap. Prove that the actual C++ load path rejects invalid magic/version/flags, style/TOC and interval ordering/count, non-scalar Unicode, offset/length overflow, truncated tables/bitmaps, invalid geometry or padding, and missing or unusable required glyphs. Exercise valid subsets and malformed fixtures in the actual C++ path, including partial registration and cleanup. Host Python validation is evidence about the candidate assets. M4 must verify the same safety properties at runtime before an app-owned font can be drawn. If the existing loader cannot provide them within the approved allowlist, stop for scope review. |

## Release without a review

The owner may release a revision that nobody reviewed. List it in `WAIVED_REVISIONS` in `candidate_pin.py`, with the date
of the decision. The pack stays `candidate` with no reviewer, the pin gets `releaseAllowed = true` and
`editoriallyApproved = false`, and the app's About page says that no fluent reader checked the content.
