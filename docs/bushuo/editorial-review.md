# Beginner prototype editorial handoff

**No human review was done.** On 29 December 2026 the owner decided to release the current content without one. Revision 0.1.1 contains 50 selected lexical entries and 10 short Tatoeba sentence pairs. Every content row has a pending review record. This is a curated beginner collection, with no official HSK completeness claim.

The vocabulary covers pronouns, basic verbs, food and drinks, numbers and classifiers, visually similar forms and contrasting tones. The reading examples include 他 and 她 in parallel constructions, tea and coffee with 和 and 还是, 两杯 and 一个, a numbered lesson with 二, and a short 妈／马／骂／吗 tone contrast. The constructed tone example is a human-contributed corpus sentence and is appropriate to review as articulation practice. Check whether its artificial context fits the reading set.

The current content and the sheet for the reviewer are in [editorial-content.md](editorial-content.md). The text below describes revision 0.1.1.

## Original note briefs for a human author

These are optional editorial tasks. The prototype may ship without notes. If adding notes, supply original text and an explicit license compatible with CC BY-SA 4.0 for the embedded note. Arrange independent review of each note before adding an approval record.

| Attach to | Brief for author and reviewer |
|---|---|
| 和 / 还是 | Explain the difference between adding items and offering a choice in a question. Use Tatoeba 335007 and 335008 as the contrast. Check the gloss and neutral tone proposed for 还是 in the selected context. |
| 二 / 两 | Contrast ordinal or digit use with quantity before a classifier. Review Tatoeba 10696066 and 3378084. Check that a beginner explanation leaves room for the uses it deliberately omits. |
| 个 / 杯 | Contrast a general classifier with a cup measure. Use Tatoeba 2221089 and 335007. Review citation `gè` versus ordinary unstressed usage. Verify the chosen segmentation and how to explain the actual pronunciation of 一 in context. |
| 妈 / 麻 / 马 / 骂 / 吗 | Decide whether to keep all five forms as a controlled contrast. Review Tatoeba 510212 separately. Check that the neutral question particle and the neutral syllable in 妈妈 are clear, and that lexical tone, tone sandhi and pitch in connected speech are not conflated. |

## Review questions and acceptance

- Independently verify all 50 readings, written forms, English glosses and chosen senses. Pay particular attention to the clipped definition for 日, the standalone teaching value of 目 and 入, and the beverage ordering sense of 来. This draft does not infer separate character mastery from a word.
- Check all 10 Mandarin texts against the direct translations. The single remediation correction is `Dì-èr` at the start of Tatoeba 10696066, independently checked against GB/T 16159–2012 §6.1.5.4. The source sentence, translation, source references and stable IDs are unchanged. Check the rest of that example and the other nine, particularly the word boundaries in `xiǎngyào` and `háishi` and treatment of neutral syllables. Check whether learners need contextual guidance on 一, 不 and third-tone sequences. Mark examples that need additional vocabulary support or substitution.
- Confirm contributor and license attribution and any extra notices required for distribution. Review the font's Simplified Chinese forms locally. Device rendering acceptance is a later milestone.
- Assign a new immutable pack revision for changes or sign-off. If a gloss changes while the taught meaning stays the same, record the independent review using the [gloss correction workflow](pack-format.md#reviewed-gloss-corrections). If the taught meaning changes, assign new sense and vocabulary IDs. If the reading changes, assign a new vocabulary ID. Regenerate the font subsets if new scalars appear, then regenerate the pack and indexes. Keep row-level evidence for the exact revision the reviewer accepts. The owner must separately approve and pin its ledger append before release validation can pass.
