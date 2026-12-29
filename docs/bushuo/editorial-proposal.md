# Editorial proposal for the 0.1.1 study content

Status: proposal of 29 December 2026. Nothing here is applied. The implementing
agent checked all 50 cards and 10 sentences. That is not the review by a named
person that the pack needs for approval.

References: GB/T 16159 (pinyin spelling, [text](https://pinyin.info/rules/pinyinrules_simp.html)),
CC-CEDICT and Tatoeba (the pack's sources), the 300-word HSK 3.0 level 1 list
([copy](https://hanyuguide.com/vocabulary/hsk-3-level-1)), and [a grammar note on
adjectives without 很](https://languagelog.ldc.upenn.edu/nll/?p=19478).

## Result

- Hanzi: all 50 cards and 10 sentences are correct Simplified Chinese.
- Pinyin: all 50 card readings are correct. One sentence needs a spacing change.
- English: 14 cards need a clearer meaning or a note. No card is wrong enough to teach a false word.
- Sentences: 9 are natural enough to keep. One should change its Chinese text.
- Examples: 18 cards have no sentence. Two of them could use sentence 7.

The pinyin shows the dictionary tone of 一, 不 and third-tone pairs, as the
standard asks. Speakers change some of these tones (不 before a fourth tone, 你好).
The app does not teach that. 个 keeps gè, although
people often say it without a tone.

## Proposed corrections

| Item | Now | Proposed | Why |
|---|---|---|---|
| 她 | she | she; her | 他 already says "he; him" |
| 二 | two | two (the number) | 二 and 两 have the same answer now |
| 两 | two | two (of something) | Used before a measure word, as in 两杯 |
| 个 | (classifier used before a noun that has no specific classifier) | general measure word | Shorter, same meaning |
| 杯 | classifier for certain containers of liquids: glass, cup | measure word: cup, glass | Shorter, same meaning |
| 吗 | (question particle for "yes-no" questions) | makes a yes-no question | Shorter, same meaning |
| 的 | of; ~'s (possessive particle) | 's; of (links owner and thing) | Easier to read |
| 还是 | or | or (in a choice question) | Statements use 或者 |
| 妈妈 | mother | mom; mother | Same word level as 妈 |
| 来 | to come | to come; to bring (an order) | Sentence 6 uses the second sense |
| 想 | to think (about) | to think; would like | 想要 in sentence 7 means "would like" |
| 日 | day of the month | day; sun | The current text is one narrow sense |
| Sentence 5 | Wǒ hē le | Wǒ hēle | The standard joins a verb and 了 |
| Sentence 5 | I had two cups of tea. | I drank two cups of tea. | Matches 喝 "to drink" |
| Sentence 7 | not linked to 想 and 要 | linked to both, with a note that 想要 is one word | Two more cards get an example |
| Sentence 9 | 第二课容易。 | 第二课很容易。 Dì-èr kè hěn róngyì. | Without 很 the sentence sounds like a comparison. 很 is weak here, so the translation stays and a note should say why |
| Sentence 10 | Is Mother scolding the horse? | Is Mom scolding the horse? | Matches the card |

目 "eye" and 入 "to enter" are correct, but in modern speech they appear mostly
inside longer words. Add "(in compounds)" to both.

## Choices for the owner

1. **Replace 麻 "to feel numb" with 很 hěn "very".** 麻 is there only for the tone
   set 妈 麻 马 骂. It is not a beginner word and has no sentence. 很 is a level 1 word
   and the corrected sentence 9 needs it. Recommended. The second reader would rather
   keep 麻 for the full set of tones.
2. **Keep 目 and 入.** They make the look-alike pairs 日/目 and 人/入. They are not
   level 1 words. Recommended to keep, with the note above.
3. **Accept cards without a sentence.** After these changes 15 cards have none: 你们,
   他们, 有, 三, 吃, 水, 牛奶, 米饭, 妈, 好, 书, 日, 目, 人, 入. The app works without one.
   Recommended to accept now and add sentences in the next pack.
4. **Who signs the review.** Approval needs a real name and date. Recommended: one
   fluent Mandarin reader checks this page once.

The order can stay: pronouns, basic verbs and particles, numbers, food and drink,
tone set, everyday verbs, people and things. 第 and 了 appear in sentences without a
card. That is acceptable, because each sentence has a translation.

## After approval

Apply the changes as pack revision 0.2.0. 想, 来, 日 and 麻/很 change what is taught, so
they need new sense and vocabulary IDs. 很 also needs a new lexeme ID and a new font
subset, and the new text of sentence 9 needs a new example ID. State the changes to
the Tatoeba sentences in the credits. Then regenerate `CandidatePin.h`, build again,
and use the new `/bushuo` folder with the new firmware.
