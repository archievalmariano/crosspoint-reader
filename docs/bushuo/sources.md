# M2 source and font ledger

The row-level ledger in `tools/bushuo/candidate/attribution.jsonl` records 84 entries, including each selected CC-CEDICT line, each Tatoeba sentence and translation, each example's dictionary reading alignment, and the font source. Except for the edits listed under revision 0.2.2, the pack retains the source sentence and translation text. It uses selected CC-CEDICT sense excerpts and structured citation-reading annotations. The prototype rights and attribution are tracked by component.

| Source | Pinned evidence | Terms and use |
|---|---|---|
| [CC-CEDICT via MDBG](https://www.mdbg.net/chinese/dictionary?page=cedict) | Official UTF-8 gzip header `2026-11-18T03:25:44Z`. SHA-256 `d7fbcfb99159d27db22787f515fd5548356607f8d9d381cb5c90917e3e7e0547`. The ledger records traditional/simplified headwords, source reading and exact line hash. | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/legalcode). Selection, excerpting, normalization and tone conversion are marked as modifications. |
| [Tatoeba text](https://en.wiki.tatoeba.org/articles/show/using-the-tatoeba-corpus) | Retrieved 2026-11-19 Manila. The sentence API identified every selected Chinese text as `Hans` and every selected English translation as a direct link. Both records had owner usernames, license values and `is_unapproved=false`. Ledger contains both IDs, links, usernames, text SHA-256 and exact retrieved linked-response hashes. | API returned [CC BY 2.0 France](https://creativecommons.org/licenses/by/2.0/fr/legalcode.fr) for both records in every selected pair. The dictionary-derived pinyin is separate and no Tatoeba transcription is copied into the pack. |
| [Noto Sans CJK SC 2.004](https://github.com/notofonts/noto-cjk/releases/tag/Sans2.004) | Official SC release ZIP contains `NotoSansCJKsc-Regular.otf`, SHA-256 `2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b`, and `LICENSE`, SHA-256 `6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2`. Both were independently matched to the inputs used. | SIL OFL 1.1. Copyright 2014–2021 Adobe. The converted subsets are named **Bushuo SC Card** and **Bushuo SC Body**. The bundled notice includes the release OFL and source copyright. |
| [Pinyin orthography](https://www.moe.gov.cn/ewebeditor/uploadfile/2015/01/13/20150113091717604.pdf) | GB/T 16159–2012 §6.1.5.4. | The standard calls for a hyphen after ordinal 第. The 0.1.1 example with Tatoeba Mandarin ID 10696066 and English ID 276007 thus uses `Dì-èr` in place of the earlier `Dì’èr`. Only that separator/display spelling and the revision markers changed. The original source sentence, English translation, and attribution and identity records are retained. This is an orthography check only. |

The two Creative Commons notices describe this pack's edits, and the full legal codes are now included for offline access. CC BY-SA 4.0 uses the exact publisher [plain-text code](https://creativecommons.org/licenses/by-sa/4.0/legalcode.txt) after the attribution notice. CC BY 2.0 France uses the publisher's full French [legal-code section](https://creativecommons.org/licenses/by/2.0/fr/legalcode.fr), copied byte-for-byte inside a standalone HTML document with the attribution notice. The website shell and scripts are excluded. The OFL notice and full text are unchanged. Creative Commons makes its legal code and accompanying notices available under CC0. [Creative Commons policy](https://creativecommons.org/policies/).

| Code | Retrieved SHA-256 | Pack bytes |
|---|---|---:|
| CC BY-SA 4.0 publisher text | `28a9529c7d0bb4dc51f4bf5c116a3d16ef247a052f7591466768ddf563fd1cf5` | 20,603 |
| CC BY 2.0 FR publisher HTML page | `af7aa6ed04132bce6a42a5636627e48daa8dce274c401463e99358d49413d60b` | 25,859 |
| OFL 1.1 Noto release text | `6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2` | 4,513 |

The 25,146-byte French publisher section hash is `0d3db06669f7ff202de573ef0c115068c401e82d126189843e8095ef6921447a`. Contributor attribution remains in the row-level ledger. These checks substantiate the source declarations, and they grant no additional content rights. The future distributor should check whether its delivery method needs additional notices. Any optional human-authored note needs recorded compatible terms before inclusion.

## Revision 0.2.2

- Manifest SHA-256 `46b0658836a75f0b4dbe33ca9f59fd3cd879d22f59a194fbe22a6345b54b13a1`. 51 words, 10 sentences, 226,227
  bytes in 12 files. Two builds matched byte for byte.
- 很 comes from the CC-CEDICT file dated in the ledger row, gzip SHA-256
  `5a0248e6068f347aa9c74c9ca12f83b1b89dc32b1e4c23eca57d3c5aec69acdb`.
- Three Tatoeba texts were edited: the English of sentences 5 and 10, and the Chinese of sentence 9. The ledger states each
  change. The other texts are unchanged.
- Fonts from the same Noto file and tools as before, which first reproduced the 0.1.1 fonts exactly. Card: 56 glyphs,
  SHA-256 `6980623af444b12e1eeaf321056a62068c1e7a521c2e97c079dca5dfb2b1ddce`. Body: 158 glyphs, SHA-256
  `e2e6bdbb081aedb806eb41047fcd1db6a9f6365aac9d45ea5e5dcc6c11c76028`.
- The notes on 想 and 很 were written for this pack, drafted by software, under CC BY-SA 4.0. Revisions 0.2.0
  and 0.2.1 were earlier drafts of the same content and were never released.

## Revision 0.1.1, exact measured prototype

- The final M2-A host checkpoint passed all 40 tests. Candidate builds in two isolated output directories matched byte for byte across all 12 files. Both passed host validation and the candidate remained ineligible for release validation. The two shipped font binaries matched their existing hashes. This check repackaged the existing subsets.
- Revision 0.1.1 active manifest SHA-256 `2d7eb8634fd8707919d1a627572b3e58ac963530357be8dc7d467b210bf5bf34`. Revision 0.1.0 manifest SHA-256 `74a521434966feb5268ae3853b4e93eec8167f770253660bde257cfb48aeb0af` is retained in the host history as a superseded candidate.
- SD tree size **222,048 bytes (216.8 KiB)**, up **45,649 bytes** from the 176,399-byte baseline, before filesystem overhead. Legal-code files and notices total **50,892 bytes**, up **45,648 bytes** from 5,244. Vocabulary 28,454 bytes, examples 11,448, attribution 48,227, both indexes 1,528, both fonts 79,557 and pointer plus manifest 1,942. The host history is outside the SD pack.
- Card font 55 glyphs, maximum 65 × 64 pixels, SHA-256 `fad043b87c3804e3f95025d4b95c8b5aa4d9dee0490fc1c422f6669712057a74`. Body font 158 glyphs, maximum 33 × 37 pixels, SHA-256 `3ff898cc2c5bbb9456edd56d243a10494fa909785ed00f56bd87b0ac6838ddde`.
- Estimated progress-file footprint if all 50 item identities have rows is 4,904 bytes per snapshot and 9,808 bytes across two. This comes from the design's wire format. It is not a generated artifact or a measured runtime allocation.
- No M2 firmware delta. M4/M6 must measure live internal RAM, PSRAM, font-cache use and rendering performance. The SD file sizes do not estimate free device heap.
