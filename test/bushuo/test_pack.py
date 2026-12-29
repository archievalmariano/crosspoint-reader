"""Host-only test fixtures. Synthetic records are never copied into the learning pack."""
import copy
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/bushuo"))
import candidate_pin
import cpfont
import pack
from pinyin import render_pinyin, syllable_display


def id_(number):
    return f"{number:032x}"


def token(base, tone, start, end, before="", erhua=False, capitalized=False):
    return dict(base=base, tone=tone, start=start, end=end, before=before,
                erhua=erhua, capitalized=capitalized)


def fake_font(chars):
    cps = sorted(set(map(ord, chars)))
    metrics, bitmap = [], bytearray()
    for cp in cps:
        size = 0 if cp == 0x20 else 1
        metrics.append(cpfont.GLYPH.pack(size, size, 16, 0, size, size, len(bitmap)))
        if size:
            bitmap.append(0xc0)
    return (cpfont.HEADER.pack(b"CPFONT\0\0", 4, 1, 1, bytes(19))
            + cpfont.STYLE.pack(0, len(cps), len(cps), 20, 16, -4, 0, 0, 0, 0, 0, 64)
            + b"".join(cpfont.INTERVAL.pack(cp, cp, i) for i, cp in enumerate(cps))
            + b"".join(metrics) + bytes(bitmap))


class PackTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.source = self.root / "source"
        self.output = self.root / "bushuo"
        self.source.mkdir()
        for d in ("fonts", "licenses"):
            (self.source / d).mkdir()
        self.meta = dict(schema_version=1, pack_id="test", revision="0.1.0", progress_namespace=id_(55),
                         language="zh-Hans", title="Fixture", coverage_claim="curated-prototype",
                         requires_engine_schema=1, editorial_status="candidate", font_source_ref=id_(23),
                         licenses={"CC0-1.0": "licenses/CC0.txt"})
        review = dict(status="candidate", reviewer=None, date=None, content_revision="0.1.0")
        self.v = dict(id=id_(1), lexeme_id=id_(11), sense_id=id_(12), hanzi="花儿",
                      character_codepoints=list(map(ord, "花儿")), pinyin_syllables=[token("hua", 1, 0, 2, erhua=True)],
                      pinyin_display="huār", pinyin_suffix="", meaning_en="fixture",
                      example_ids=[id_(2)], source_refs=[id_(21)], review=review)
        self.e = dict(id=id_(2), hanzi="西安。", pinyin_syllables=[
            token("xi", 1, 0, 1, capitalized=True), token("an", 1, 1, 2, "’")],
            pinyin_display="Xī’ān.", pinyin_suffix=".", translation_en="fixture.",
            vocabulary_ids=[id_(1)], source_refs=[id_(22), id_(24)], review=review)
        self.attribution = [
            dict(id=id_(n), kind=kind, affected_ids=affected, source_url="https://example.org/fixture",
                 source_identifier="fixture", source_version="v1", author="fixture",
                 license="CC0-1.0", modifications="none")
            for n, kind, affected in ((21, "dictionary", [id_(1)]), (22, "sentence", [id_(2)]),
                                      (23, "font", ["card", "body"]), (24, "translation", [id_(2)]))]
        self.write_source()

    def write_source(self):
        for name, obj in (("pack.json", self.meta), ("vocabulary.jsonl", self.v), ("examples.jsonl", self.e)):
            (self.source / name).write_bytes(pack.encode_json(obj))
        (self.source / "licenses/CC0.txt").write_text("fixture", encoding="utf-8")
        (self.source / "attribution.jsonl").write_bytes(b"".join(map(pack.encode_json, self.attribution)))
        glyphs = pack.glyph_sets({"vocabulary": [self.v], "examples": [self.e]}, "Fixture")
        for key, chars in glyphs.items():
            (self.source / f"fonts/{key}.cpfont").write_bytes(fake_font(chars))

    def verify(self):
        return pack.verify_pack(*pack.make_pack(self.source))

    def test_roundtrip_and_literal_little_endian_index(self):
        m, b = pack.make_pack(self.source)
        pack.verify_pack(m, b)
        index = b["vocabulary_index"]
        self.assertEqual(index[:12], b"BSHIDX01\1\0\0\0")
        self.assertEqual(index[44:60], bytes.fromhex(self.v["id"]))
        self.assertEqual(index[60:68], struct.pack("<II", 0, len(b["vocabulary"]) - 1))
        pack.write_pack(self.output, m, b)
        self.assertEqual((m, b), pack.read_pack(self.output))
        with self.assertRaises(FileExistsError):
            pack.write_pack(self.output, m, b)

    def test_index_multibyte_offsets_and_damage(self):
        first = pack.encode_json(self.v)
        other = dict(self.v, id=id_(4))
        data = first + pack.encode_json(other)
        index = pack.make_index(data, 512)
        self.assertEqual(pack.INDEX_ROW.unpack_from(index, 68)[1], len(first))
        for position in (8, 12, 44, 60, 64, 84, 88):
            with self.subTest(position=position):
                broken = bytearray(index)
                broken[position] ^= 0xff
                with self.assertRaisesRegex(ValueError, "byte index"):
                    pack.validate_index(bytes(broken), data, 512)
        for broken in (index[:-1], index + b"x"):
            with self.assertRaises(ValueError):
                pack.validate_index(broken, data, 512)

    def test_invalid_jsonl(self):
        for bad in (b'{"id":"\xff"}\n', b'{"id":1,"id":2}\n', b'{"id":NaN}\n',
                    b'{"id":"\\ud800"}\n', b'{"id":"\\u0000"}\n', b'{"id":1}\r\n',
                    b'{"id":1}', b'\n', b'{}\n\n', b'{"x":"' + b'x' * 2048 + b'"}\n',
                    b'{"x":[[[[[[0]]]]]]}\n', b'{"x":"e\xcc\x81"}\n'):
            with self.subTest(bad=bad[:40]), self.assertRaises(ValueError):
                list(pack.jsonl(bad, 512))

    def test_duplicate_and_count_limit(self):
        row = pack.encode_json(self.v)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            pack.make_index(row + row, 512)
        with self.assertRaisesRegex(ValueError, "count limit"):
            pack.make_index(row + pack.encode_json(dict(self.v, id=id_(4))), 1)

    def test_pinyin_tones_and_special_forms(self):
        for fields, text in ((("ma", 1), "mā"), (("ma", 2), "má"), (("ma", 3), "mǎ"),
                             (("ma", 4), "mà"), (("ma", 5), "ma"), (("lü", 4), "lǜ"),
                             (("liu", 3), "liǔ"), (("gui", 4), "guì"), (("dou", 1), "dōu"),
                             (("hua", 1, True), "huār"), (("er", 2), "ér")):
            self.assertEqual(syllable_display(*fields), text)
        self.assertEqual(render_pinyin(self.e["hanzi"], self.e["pinyin_syllables"], "."), "Xī’ān.")
        with self.assertRaises(ValueError):
            syllable_display("lv", 4)

    def test_invalid_pinyin(self):
        for field, value in (("before", ""), ("before", "'"), ("start", 0), ("end", 3),
                             ("tone", 0), ("tone", True), ("base", "nonword"), ("erhua", True)):
            bad = copy.deepcopy(self.e["pinyin_syllables"])
            bad[1][field] = value
            with self.subTest(field=field, value=value), self.assertRaises(ValueError):
                render_pinyin(self.e["hanzi"], bad, ".")
        with self.assertRaises(ValueError):
            render_pinyin("花", self.v["pinyin_syllables"], "")
        with self.assertRaisesRegex(ValueError, "suffix"):
            render_pinyin(self.e["hanzi"], self.e["pinyin_syllables"], "?")
        self.v["pinyin_display"] = "huàr"
        self.write_source()
        with self.assertRaisesRegex(ValueError, "display pinyin"):
            self.verify()

    def test_ordinal_hyphens(self):
        for text, base, tone, expected in (("第二", "er", 4, "dì-èr"),
                                           ("第一", "yi", 1, "dì-yī"),
                                           ("第三", "san", 1, "dì-sān")):
            tokens = [token("di", 4, 0, 1), token(base, tone, 1, 2, "-")]
            with self.subTest(text=text):
                self.assertEqual(render_pinyin(text, tokens, ""), expected)
                for separator in ("", " ", "’", "'", "--", "-’", "–"):
                    with self.subTest(separator=separator), self.assertRaisesRegex(ValueError, "separator"):
                        render_pinyin(text, [tokens[0], dict(tokens[1], before=separator)], "")

    def test_nonordinal_vowel_boundaries(self):
        for separator, expected in (("’", "xī’ān"), (" ", "xī ān")):
            self.assertEqual(render_pinyin("西安", [token("xi", 1, 0, 1),
                                                  token("an", 1, 1, 2, separator)], ""), expected)
        cases = [
            ("西安", [token("xi", 1, 0, 1), token("an", 1, 1, 2, sep)])
            for sep in ("-", "’ ", " -", "’’", "-’", "")
        ] + [
            ("安", [token("an", 1, 0, 1, "’")]),
            ("大二", [token("di", 4, 0, 1), token("er", 4, 1, 2, "-")]),
            ("第，二", [token("di", 4, 0, 1), token("er", 4, 2, 3, "-")]),
            ("你好", [token("ni", 3, 0, 1), token("hao", 3, 1, 2, "’")]),
        ]
        for text, tokens in cases:
            with self.subTest(text=text, tokens=tokens), self.assertRaisesRegex(ValueError, "separator"):
                render_pinyin(text, tokens, "")

    def test_joined_two_digit_ordinals(self):
        for text, tokens, expected in (
                ("第二十", [token("di", 4, 0, 1), token("er", 4, 1, 2, "-"), token("shi", 2, 2, 3)], "dì-èrshí"),
                ("第十二", [token("di", 4, 0, 1), token("shi", 2, 1, 2, "-"), token("er", 4, 2, 3, "’")], "dì-shí’èr")):
            with self.subTest(text=text):
                self.assertEqual(render_pinyin(text, tokens, ""), expected)
                for separator in (" ", "-", " -"):
                    with self.subTest(separator=separator), self.assertRaisesRegex(ValueError, "separator"):
                        render_pinyin(text, tokens[:-1] + [dict(tokens[-1], before=separator)], "")

    def test_narrow_approximate_quantity_hyphen(self):
        tokens = [token("yi", 1, 0, 1), token("er", 4, 1, 2, "-"), token("tian", 1, 2, 3, " ")]
        self.assertEqual(render_pinyin("一二天", tokens, ""), "yī-èr tiān")
        for text in ("一二三", "一二〇", "一儿天", "衣二天"):
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, "separator"):
                render_pinyin(text, tokens, "")
        with self.assertRaisesRegex(ValueError, "separator"):
            render_pinyin("一二天", [tokens[0], dict(tokens[1], before="-’"), tokens[2]], "")

    def test_ideographic_number_zero_is_reachable(self):
        record = dict(self.v, hanzi="〇", character_codepoints=[0x3007],
                      pinyin_display="líng", pinyin_syllables=[token("ling", 2, 0, 1)])
        pack.validate_record(record, "vocabulary", "0.1.0", False)
        with self.assertRaisesRegex(ValueError, "requires citation reading"):
            render_pinyin("〇", [token("ling", 3, 0, 1)], "")
        with self.assertRaisesRegex(ValueError, "only Hanzi"):
            render_pinyin("○", [token("ling", 2, 0, 1)], "")

    def test_invalid_codepoints(self):
        self.v["character_codepoints"].reverse()
        self.write_source()
        with self.assertRaisesRegex(ValueError, "codepoints"):
            self.verify()

    def test_missing_and_blank_glyphs(self):
        needed = pack.glyph_sets({"vocabulary": [self.v], "examples": [self.e]}, "Fixture")["body"]
        for data in (fake_font(needed - {"’"}), fake_font(needed)[:-1] + b"\0"):
            (self.source / "fonts/body.cpfont").write_bytes(data)
            with self.assertRaisesRegex(ValueError, "missing usable glyphs"):
                self.verify()
        with self.assertRaisesRegex(ValueError, "extent"):
            cpfont.check_font(fake_font("甲")[:-1], "甲", 40, 48)

    def test_corrupt_font_metadata(self):
        data = fake_font("甲")
        for at in (0, 8, 12, 50, 56, 72):
            bad = bytearray(data)
            bad[at] ^= 0xff
            with self.subTest(at=at), self.assertRaises(ValueError):
                cpfont.check_font(bad, "甲", 40, 48)

    def test_manifest_and_pointer_fingerprints(self):
        m, b = pack.make_pack(self.source)
        pack.write_pack(self.output, m, b)
        path = self.output / pack.pack_path(m)
        raw = (path / "vocabulary.jsonl").read_bytes()
        (path / "vocabulary.jsonl").write_bytes(raw.replace(b"fixture", b"Fixture"))
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            pack.verify_pack(*pack.read_pack(self.output))
        with (path / "manifest.json").open("ab") as f:
            f.write(b" ")
        with self.assertRaisesRegex(ValueError, "pointer manifest"):
            pack.read_pack(self.output)

    def test_manifest_incompatibility_and_traversal(self):
        for key, value in (("requires_engine_schema", 2), ("schema_version", 5),
                           ("pack_id", "../escape"), ("language", "zh-Hant"),
                           ("coverage_claim", "official-hsk")):
            with self.subTest(key=key), self.assertRaises(ValueError):
                pack.validate_meta(dict(self.meta, **{key: value}))
        m, b = pack.make_pack(self.source)
        m["fonts"]["body"]["path"] = "fonts/../body.cpfont"
        with self.assertRaisesRegex(ValueError, "asset path"):
            pack.verify_pack(m, b)

    def test_asset_symlink(self):
        target = self.source / "examples.jsonl"
        backing = self.root / "external"
        target.rename(backing)
        target.symlink_to(backing)
        with self.assertRaisesRegex(ValueError, "symlink"):
            pack.make_pack(self.source)

    def test_fat_unsafe_license_paths_and_pack_ids(self):
        for filename in ("notice.", "notice.txt.", "notice.txt ", "con.txt", "COM1.txt",
                         "lpt9.tar.txt", "aux", "bad:name", "Café.txt", "new/notice.txt"):
            with self.subTest(filename=filename), self.assertRaisesRegex(ValueError, "(?:FAT|license path)"):
                pack.license_path(f"licenses/{filename}")
        self.assertEqual(pack.license_path("licenses/CC-BY-SA-4.0.txt"), "licenses/CC-BY-SA-4.0.txt")
        with self.assertRaisesRegex(ValueError, "FAT-unsafe"):
            pack.validate_meta(dict(self.meta, pack_id="nul"))
        m, b = pack.make_pack(self.source)
        m["licenses"][0]["path"] = "licenses/notice."
        with self.assertRaisesRegex(ValueError, "FAT-unsafe"):
            pack.verify_pack(m, b)

    def test_license_exact_byte_limit(self):
        notice = self.source / "licenses/CC0.txt"
        notice.write_bytes(b"x" * pack.MAX_LICENSE)
        manifest, blobs = pack.make_pack(self.source)
        pack.verify_pack(manifest, blobs)
        self.assertEqual(manifest["licenses"][0]["bytes"], 32 * 1024)
        notice.write_bytes(b"x" * (pack.MAX_LICENSE + 1))
        with self.assertRaisesRegex(ValueError, "byte limit"):
            pack.make_pack(self.source)

    def test_record_field_size_limits(self):
        for kind, record, field in (("vocabulary", self.v, "meaning_en"),
                                    ("examples", self.e, "translation_en")):
            with self.subTest(field=field):
                pack.validate_record(dict(record, **{field: "é" * 128}), kind, "0.1.0", False)
                with self.assertRaisesRegex(ValueError, "UTF-8 byte limit"):
                    pack.validate_record(dict(record, **{field: "é" * 128 + "a"}), kind, "0.1.0", False)
        note = dict(text="汉" * 256, source_refs=[id_(25)], review=self.v["review"])
        pack.validate_record(dict(self.v, grammar_note=note), "vocabulary", "0.1.0", False)
        note["text"] += "a"
        with self.assertRaisesRegex(ValueError, "grammar note: UTF-8 byte limit"):
            pack.validate_record(dict(self.v, grammar_note=note), "vocabulary", "0.1.0", False)
        self.assertEqual(len(pack.plain("é" * 80, 160, "display pinyin").encode()), 160)
        with self.assertRaisesRegex(ValueError, "display pinyin: UTF-8 byte limit"):
            pack.validate_record(dict(self.v, pinyin_display="é" * 80 + "a"), "vocabulary", "0.1.0", False)
        self.assertEqual(len(pack.plain("é" * 256, 512, "display pinyin").encode()), 512)
        with self.assertRaisesRegex(ValueError, "display pinyin: UTF-8 byte limit"):
            pack.validate_record(dict(self.e, pinyin_display="é" * 256 + "a"), "examples", "0.1.0", False)

    def test_twelve_hanzi_limit_and_codepoints(self):
        for n in (12, 13):
            record = dict(self.v, hanzi="花" * n, character_codepoints=[ord("花")] * n,
                          pinyin_display=" ".join(["huā"] * n),
                          pinyin_syllables=[token("hua", 1, i, i + 1, " " if i else "") for i in range(n)])
            if n == 12:
                pack.validate_record(record, "vocabulary", "0.1.0", False)
            else:
                with self.assertRaisesRegex(ValueError, "Hanzi length"):
                    pack.validate_record(record, "vocabulary", "0.1.0", False)

    def test_title_reviewer_and_jsonl_byte_boundaries(self):
        pack.validate_meta(dict(self.meta, title="汉" * 32))
        with self.assertRaisesRegex(ValueError, "pack title: UTF-8 byte limit"):
            pack.validate_meta(dict(self.meta, title="汉" * 32 + "a"))
        signed = dict(status="approved", reviewer="é" * 50, date="2026-11-19",
                      content_revision="0.1.0")
        pack.review(signed, "0.1.0", True)
        with self.assertRaisesRegex(ValueError, "reviewer: UTF-8 byte limit"):
            pack.review(dict(signed, reviewer=signed["reviewer"] + "a"), "0.1.0", True)
        raw = pack.encode_json({"text": "a" * (pack.MAX_RECORD - len(b'{"text":""}'))})
        self.assertEqual(next(pack.jsonl(raw, 1))[1], pack.MAX_RECORD)
        with self.assertRaisesRegex(ValueError, "JSON byte limit"):
            list(pack.jsonl(raw.replace(b'"}', b'a"}'), 1))

    def test_provenance_and_link_failures(self):
        self.attribution[1]["affected_ids"] = [id_(1)]
        self.write_source()
        with self.assertRaisesRegex(ValueError, "affected IDs"):
            self.verify()
        self.v["example_ids"] = []
        self.write_source()
        with self.assertRaisesRegex(ValueError, "asymmetric"):
            self.verify()

    def test_review_pending_and_note_has_own_review(self):
        manifest, blobs = pack.make_pack(self.source)
        with self.assertRaisesRegex(ValueError, "editorially pending"):
            pack.verify_pack(manifest, blobs, require_reviewed=True)
        self.v["grammar_note"] = dict(text="Fixture", source_refs=[id_(25)], review=self.v["review"])
        self.attribution.append(dict(self.attribution[0], id=id_(25), kind="note"))
        self.write_source()
        self.verify()
        self.v["grammar_note"]["review"] = dict(self.v["review"], reviewer="invented")
        self.write_source()
        with self.assertRaisesRegex(ValueError, "no sign-off"):
            self.verify()

    def test_missing_translation_role(self):
        self.attribution[-1]["kind"] = "dictionary"
        self.write_source()
        with self.assertRaisesRegex(ValueError, "translation attribution"):
            self.verify()

    def test_block_undated_approval(self):
        self.meta["editorial_status"] = "approved"
        self.v["review"] = dict(self.v["review"], status="approved", reviewer="Fixture reviewer")
        self.write_source()
        with self.assertRaisesRegex(ValueError, "review date"):
            self.verify()

    def test_approved_pack_can_register_and_pass_release_validation(self):
        self.meta["editorial_status"] = "approved"
        signoff = dict(status="approved", reviewer="Synthetic reviewer (test only)",
                       date="2026-11-19", content_revision="0.1.0")
        self.v["review"] = self.e["review"] = signoff
        self.v["grammar_note"] = dict(text="Fixture", source_refs=[id_(25)], review=signoff)
        self.attribution.append(dict(self.attribution[0], id=id_(25), kind="note"))
        self.write_source()
        manifest, blobs = pack.make_pack(self.source)
        pack.verify_pack(manifest, blobs, require_reviewed=True)
        history = self.root / "history.json"
        updated = self.root / "updated.json"
        history.write_bytes(pack.encode_json({"schema_version": 1, "revisions": []}))
        verify = ["validate", str(self.output), "--require-reviewed"]
        record = ["history-record", str(self.output), str(updated), "--history"]
        with redirect_stdout(StringIO()) as output, redirect_stderr(StringIO()) as errors:
            self.assertEqual(pack.main(["build", str(self.source), str(self.output), "--history", str(history)]), 0)
            self.assertEqual(pack.main(record + [str(history)]), 0)
            self.assertEqual(pack.main(["validate", str(self.output), "--history", str(updated)]), 0)
            self.assertIn('"verification": "host"', output.getvalue())
            self.assertEqual(pack.main(verify + ["--history", str(updated)]), 1)
            self.assertIn("release validation forbids", errors.getvalue())
            entry = next(iter(pack.read_history(updated).revisions.values()))
            pin = ((1, pack.sha(pack.encode_json([entry]))),)
            with patch.object(pack, "HISTORY_PATH", updated), patch.object(pack, "HISTORY_CHECKPOINTS", pin):
                self.assertEqual(pack.main(verify), 0)
                self.assertIn('"verification": "release"', output.getvalue())
                self.assertEqual(pack.main(verify + ["--previous", str(self.output)]), 1)
                changed = dict(entry, manifest_sha256="a" * 64)
                updated.write_bytes(pack.PackHistory(dict(schema_version=1, revisions=[changed])).encode())
                self.assertEqual(pack.main(verify), 1)
                self.assertIn("checkpoint digest mismatch", errors.getvalue())
        self.assertEqual(pack.read_history(updated).revisions[("test", "0.1.0")]["editorial_status"], "approved")
        self.assertFalse(pack.read_history(history).revisions)

    def test_reviewed_correction_requires_an_approved_append_for_release(self):
        def run(args, expected, message):
            with redirect_stdout(StringIO()) as output, redirect_stderr(StringIO()) as errors:
                status = pack.main(args)
            result = output.getvalue() + errors.getvalue()
            self.assertEqual(status, expected, result)
            self.assertIn(message, result)

        review = dict(status="approved", reviewer="Synthetic reviewer (test only)",
                      date="2026-11-19", content_revision="0.1.0")
        self.meta["editorial_status"] = "approved"
        self.v["review"] = self.e["review"] = review
        self.write_source()
        manifest, blobs = pack.make_pack(self.source)
        content, _ = pack.verify_pack(manifest, blobs, require_reviewed=True)
        first = pack.history_entry(content, manifest, pack.sha(pack.encode_json(manifest)))
        canonical = self.root / "canonical.json"
        canonical.write_bytes(pack.encode_json(dict(schema_version=1, revisions=[first])))
        first_pin = (1, pack.sha(pack.encode_json([first])))

        self.meta["revision"] = "0.1.1"
        self.v["review"] = self.e["review"] = dict(review, content_revision="0.1.1")
        self.v["meaning_en"] = "fixture."
        self.write_source()
        evidence = self.root / "corrections.json"
        evidence.write_bytes(pack.encode_json([dict(
            item_id=self.v["id"], lexeme_id=self.v["lexeme_id"], sense_id=self.v["sense_id"],
            hanzi=self.v["hanzi"], reading=[["hua", 1, True, 0, 2]], old_meaning_en="fixture",
            new_meaning_en="fixture.", from_revision="0.1.0", revision="0.1.1",
            review=dict(decision="same-taught-sense", reviewer=review["reviewer"], date=review["date"],
                        evidence="fixture/review"))]))
        proposal = self.root / "proposal.json"
        correction_args = ["--corrections", str(evidence)]
        build = ["build", str(self.source), str(self.output)]
        verify = ["validate", str(self.output), "--require-reviewed"]
        with patch.object(pack, "HISTORY_PATH", canonical), patch.object(pack, "HISTORY_CHECKPOINTS", (first_pin,)):
            run(build, 1, "without a reviewed correction")
            run(build + correction_args, 0, '"verification": "host"')
            run(["history-record", str(self.output), str(proposal)] + correction_args, 0, "Recorded test 0.1.1")
            run(["history-check-append", str(proposal)], 0, '"verification": "proposal-only"')
            run(verify, 1, "without a reviewed correction")
            run(verify + ["--history", str(proposal)], 1, "release validation forbids")
            canonical.write_bytes(proposal.read_bytes())
            run(verify, 1, "unapproved appends")

        revisions = list(pack.read_history(canonical).revisions.values())
        next_pin = (len(revisions), pack.sha(pack.encode_json(revisions)))
        with patch.object(pack, "HISTORY_PATH", canonical), patch.object(pack, "HISTORY_CHECKPOINTS", (first_pin, next_pin)):
            run(verify, 0, '"verification": "release"')
            self.assertIn("editoriallyApproved = true;", candidate_pin.render(self.source))


class HistoryTest(unittest.TestCase):
    original = dict(id=id_(1), lexeme_id=id_(11), sense_id=id_(12), hanzi="花",
                    meaning_en="flower", pinyin_syllables=[token("hua", 1, 0, 1)])
    kept = dict(id=id_(2), lexeme_id=id_(21), sense_id=id_(22), hanzi="火",
                meaning_en="fire", pinyin_syllables=[token("huo", 3, 0, 1)])

    def entry(self, revision, vocabulary, **overrides):
        manifest = dict(pack_id="test", revision=revision, progress_namespace=id_(55),
                        editorial_status="approved") | overrides
        return pack.history_entry({"vocabulary": vocabulary, "examples": []}, manifest,
                                  pack.sha(pack.encode_json([manifest, vocabulary])))

    def setUp(self):
        self.first = self.entry("0.1.0", [self.original, self.kept])
        self.removal = self.entry("0.1.1", [self.kept])
        raw = pack.encode_json(dict(schema_version=1, revisions=[self.first, self.removal]))
        self.ledger = pack.PackHistory(pack.parse_json(raw, pack.MAX_HISTORY))

    def test_reintroduction_retains_identity_after_roundtrip(self):
        same = dict(self.original, pinyin_syllables=[token("hua", 1, 0, 1, capitalized=True)])
        reintroduced = self.entry("0.1.2", [self.kept, same])
        self.ledger.add(reintroduced)
        restored = pack.PackHistory(pack.parse_json(self.ledger.encode(), pack.MAX_HISTORY))
        self.assertTrue(restored.check(reintroduced))
        self.assertEqual(len(restored.revisions), 3)
        self.assertEqual(restored.claims[id_(1)], self.ledger.claims[id_(1)])

    def test_changed_meaning_after_removal_blocks_reused_sense_even_with_new_item(self):
        changed = dict(self.original, meaning_en="spend")
        with self.assertRaisesRegex(ValueError, "sense ID"):
            self.ledger.add(self.entry("0.1.2", [self.kept, changed]))
        changed_with_new_item = dict(changed, id=id_(99), pinyin_syllables=[token("hua", 2, 0, 1)])
        with self.assertRaisesRegex(ValueError, "sense ID"):
            self.ledger.add(self.entry("0.1.2", [self.kept, changed_with_new_item]))
        with self.assertRaisesRegex(ValueError, "vocabulary ID"):
            self.ledger.add(self.entry("0.1.2", [self.kept, dict(changed, sense_id=id_(98))]))
        self.ledger.add(self.entry("0.1.2", [self.kept, dict(changed, id=id_(99), sense_id=id_(98))]))

    def test_changed_pronunciation_after_removal_blocks_reused_item(self):
        changed = dict(self.original, pinyin_syllables=[token("hua", 2, 0, 1)])
        with self.assertRaisesRegex(ValueError, "vocabulary ID"):
            self.ledger.add(self.entry("0.1.2", [self.kept, changed]))
        self.ledger.add(self.entry("0.1.2", [self.kept, dict(changed, id=id_(99))]))

    def test_reassigned_ids_are_rejected(self):
        for overrides in (dict(id=id_(99)), dict(sense_id=id_(98), id=id_(99)),
                          dict(lexeme_id=id_(97), sense_id=id_(98), id=id_(99))):
            with self.subTest(overrides=overrides), self.assertRaisesRegex(ValueError, "assigned a new ID"):
                self.ledger.add(self.entry("0.1.2", [self.kept, dict(self.original, **overrides)]))

    def test_namespace_reuse_and_cross_pack_id_reuse_are_rejected(self):
        for overrides, message in ((dict(progress_namespace=id_(70)), "changed progress namespace"),
                                   (dict(pack_id="another"), "namespace reused"),
                                   (dict(pack_id="another", progress_namespace=id_(70)), "ID .* reused")):
            with self.subTest(overrides=overrides), self.assertRaisesRegex(ValueError, message):
                self.ledger.add(self.entry("0.1.2", [self.original], **overrides))

    def test_revision_duplicates_and_modified_bytes_are_rejected(self):
        self.assertTrue(self.ledger.check(self.first))
        with self.assertRaisesRegex(ValueError, "duplicate revision"):
            self.ledger.add(self.first)
        with self.assertRaisesRegex(ValueError, "duplicate revision"):
            pack.PackHistory(dict(schema_version=1, revisions=[self.first, self.first]))
        with self.assertRaisesRegex(ValueError, "same pack revision changed"):
            self.ledger.check(dict(self.first, manifest_sha256="a" * 64))

    def test_malformed_history_fails_closed(self):
        for field, value in (("manifest_sha256", "bad"), ("claims", []), ("revision", "01.1.0"),
                             ("editorial_status", "released")):
            with self.subTest(field=field), self.assertRaises(ValueError):
                pack.PackHistory(dict(schema_version=1, revisions=[dict(self.first, **{field: value})]))

    def correction(self, new, target="0.1.2", source="0.1.0"):
        return dict(item_id=id_(1), lexeme_id=id_(11), sense_id=id_(12), hanzi="花",
                    reading=[["hua", 1, False, 0, 1]], old_meaning_en="flower", new_meaning_en=new,
                    from_revision=source, revision=target,
                    review=dict(reviewer="Synthetic reviewer (test only)", date="2026-11-19",
                                evidence="fixture/correction-review", decision="same-taught-sense"))

    def corrected(self, new, revision="0.1.2", **metadata):
        return self.entry(revision, [self.kept, dict(self.original, meaning_en=new)], **metadata) | {
            "corrections": [self.correction(new, revision)]
        }

    def test_reviewed_punctuation_and_wording_corrections_keep_ids(self):
        first = self.corrected("flower.")
        self.ledger.add(first)
        second = self.corrected("a flower", "0.1.3")
        second["corrections"][0].update(old_meaning_en="flower.", from_revision="0.1.2")
        self.ledger.add(second)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "history.json"
            path.write_bytes(self.ledger.encode())
            restored = pack.read_history(path)
        self.assertTrue(restored.check(second))
        self.assertTrue(restored.check(self.first))
        self.assertEqual(restored.claims[id_(1)][2], self.first["claims"]["vocabulary"][id_(1)])
        self.assertEqual(restored.approved_senses[id_(12)][1], "0.1.3")

    def test_correction_rejects_missing_wrong_or_stale_evidence(self):
        for key, value in (("revision", "0.1.1"), ("from_revision", "0.1.1"),
                           ("old_meaning_en", "rose"), ("new_meaning_en", "spend"),
                           ("item_id", id_(2)), ("hanzi", "花儿"), ("reading", [["hua", 2, False, 0, 1]])):
            candidate = self.corrected("flower.")
            candidate["corrections"][0][key] = value
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "correction"):
                self.ledger.add(candidate)
        for review_change in (dict(evidence=""), dict(decision="different-sense")):
            candidate = self.corrected("flower.")
            candidate["corrections"][0]["review"].update(review_change)
            with self.subTest(review_change=review_change), self.assertRaisesRegex(ValueError, "correction"):
                self.ledger.add(candidate)
        candidate = self.corrected("flower.")
        self.ledger.add(candidate)
        stale = self.corrected("a flower", "0.1.3")
        with self.assertRaisesRegex(ValueError, "current recorded sense"):
            self.ledger.add(stale)

    def test_candidate_correction_does_not_change_approved_head(self):
        candidate = self.corrected("flower.", editorial_status="candidate")
        self.ledger.add(candidate)
        self.assertEqual(self.ledger.candidate_senses[id_(12)][1], "0.1.2")
        self.assertEqual(self.ledger.approved_senses[id_(12)][1], "0.1.0")
        release = self.corrected("flower.", "0.1.3")
        with self.assertRaisesRegex(ValueError, "without a reviewed correction"):
            self.ledger.add({k: v for k, v in release.items() if k != "corrections"})
        self.ledger.add(release)
        self.assertEqual(self.ledger.approved_senses[id_(12)][1], "0.1.3")

    def test_authority_rejects_truncation_substitution_and_unpinned_correction(self):
        pins = ((1, pack.sha(pack.encode_json([self.first]))),
                (2, pack.sha(pack.encode_json([self.first, self.removal]))))
        with patch.object(pack, "HISTORY_CHECKPOINTS", pins):
            pack.check_history_checkpoints(self.ledger)
            for revisions, message in (([self.removal], "truncated"),
                                       ([self.removal, self.first], "digest mismatch"),
                                       ([self.first, dict(self.removal, manifest_sha256="f" * 64)], "digest mismatch")):
                ledger = pack.PackHistory(dict(schema_version=1, revisions=revisions))
                with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                    pack.check_history_checkpoints(ledger)
            self.ledger.add(self.corrected("flower."))
            pack.check_history_checkpoints(self.ledger, proposal=True)
            with self.assertRaisesRegex(ValueError, "unapproved appends"):
                pack.check_history_checkpoints(self.ledger)


class CandidateTest(unittest.TestCase):
    def test_shipped_pack_assets(self):
        source = Path(pack.__file__).parent / "candidate"
        manifest, blobs = pack.make_pack(source)
        content, glyphs = pack.verify_pack(manifest, blobs)
        status = manifest["editorial_status"]
        self.assertEqual(len(content["vocabulary"]), 51)
        self.assertEqual(len(content["examples"]), 10)
        self.assertEqual({v["hanzi"] for v in content["vocabulary"] if "grammar_note" in v}, {"想", "很"})
        self.assertEqual(glyphs, {"card": 56, "body": 158})
        history = pack.read_history(pack.HISTORY_PATH)
        self.assertTrue(history.check(
            pack.entry_for(history, content, manifest, pack.sha(pack.encode_json(manifest)))))
        self.assertTrue(all(record["review"]["status"] == status
                            for records in content.values() for record in records))
        if status == "approved":
            pack.verify_pack(manifest, blobs, require_reviewed=True)
        else:
            with self.assertRaisesRegex(ValueError, "editorially pending"):
                pack.verify_pack(manifest, blobs, require_reviewed=True)

    def test_a_waiver_releases_without_claiming_a_review(self):
        source = Path(pack.__file__).parent / "candidate"
        pin = candidate_pin.render(source)
        self.assertIn("editoriallyApproved = false;", pin)
        self.assertIn("releaseAllowed = true;", pin)
        with patch.object(candidate_pin, "WAIVED_REVISIONS", ("0.1.1",)):
            self.assertIn("releaseAllowed = false;", candidate_pin.render(source))


if __name__ == "__main__":
    unittest.main()
