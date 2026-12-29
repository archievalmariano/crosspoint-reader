#!/usr/bin/env python3
"""Build and validate version 1 不说 packs. Python standard library only."""
import argparse
import datetime as dt
import hashlib
import json
import re
import struct
import sys
import unicodedata
from pathlib import Path

from cpfont import check_font
from pinyin import is_han, render_pinyin

KIB = 1024
MAX_RECORD = 2 * KIB
MAX_MANIFEST = 8 * KIB
MAX_POINTER = KIB
MAX_DEPTH = 6
MAX_HISTORY_DEPTH = 7
MAX_LICENSE = 32 * KIB
MAX_HISTORY = 32 * 1024 * KIB
IDENT = r"[0-9a-f]{32}"
HASH = r"[0-9a-f]{64}"
SLUG = r"[a-z0-9][a-z0-9-]{0,31}"
REVISION = r"(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}"
LICENSE_ID = r"[A-Za-z0-9][A-Za-z0-9.-]{0,63}"
INDEX_HEADER = struct.Struct("<8sI32s")
INDEX_ROW = struct.Struct("<16sII")
INDEX_MAGIC = b"BSHIDX01"
HISTORY_PATH = Path(__file__).with_name("pack-history.json")
# Retain every owner-approved checkpoint. See docs/bushuo/pack-format.md.
HISTORY_CHECKPOINTS = ((2, "ee66196114d28cc3e865dcb3f35d53edee00a6a59a97058ff182dd6ad41883e2"),
                       (3, "b185febf1c2812c439a7da66cb86858817333fac984725b1c3043c77371091fb"),
                       (4, "3c0eaf0bcc14f4809a97b77771ea652a4cada0b1df27ea3443086a2832dca53c"),
                       (5, "9679d3c325b551608323e2b343a04810c24fd7d0e9618762c59929bf8b099f9b"))
CLAIM_LIMITS = {"lexeme": 512, "sense": 512, "vocabulary": 512, "example": 64}
INDEX_SPECS = {"vocabulary": 512, "examples": 64}
ASSETS = {
    "vocabulary": ("vocabulary.jsonl", 1024 * KIB),
    "vocabulary_index": ("vocabulary.idx", INDEX_HEADER.size + 512 * INDEX_ROW.size),
    "examples": ("examples.jsonl", 128 * KIB),
    "examples_index": ("examples.idx", INDEX_HEADER.size + 64 * INDEX_ROW.size),
    "attribution": ("attribution.jsonl", 128 * KIB),
}
FONTS = {"card": ("fonts/card.cpfont", 32, 80, 80),
         "body": ("fonts/body.cpfont", 16, 40, 48)}
TITLE = "不说"
PINYIN_GLYPHS = "āáǎàēéěèīíǐìōóǒòūúǔùǖǘǚǜüĀÁǍÀĒÉĚÈĪÍǏÌŌÓǑÒŪÚǓÙǕǗǙǛÜ’"
META = {"schema_version", "pack_id", "revision", "progress_namespace", "language", "title",
        "coverage_claim", "requires_engine_schema", "editorial_status"}
RECORD_COMMON = {"id", "pinyin_display", "pinyin_syllables", "pinyin_suffix", "source_refs", "review"}
VOCAB_FIELDS = RECORD_COMMON | {"lexeme_id", "sense_id", "hanzi", "character_codepoints",
                               "meaning_en", "example_ids"}
EXAMPLE_FIELDS = RECORD_COMMON | {"hanzi", "translation_en", "vocabulary_ids"}
ATTR_FIELDS = {"id", "kind", "source_url", "source_identifier", "source_version", "author",
               "license", "modifications", "affected_ids"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def fields(obj, expected, optional=()):
    require(type(obj) is dict and expected <= obj.keys() <= expected | set(optional),
            "missing or unexpected fields")


def match(value, pattern, label):
    require(type(value) is str and re.fullmatch(pattern, value) is not None, f"invalid {label}")
    return value


def integer(value, lo, hi, label):
    require(type(value) is int and lo <= value <= hi, f"invalid {label}")


def plain(value, limit, label, empty=False):
    require(type(value) is str and (empty or value.strip() != ""), f"invalid {label}")
    require(not any(unicodedata.category(c).startswith("C") for c in value),
            f"{label}: disallowed control, surrogate or unassigned scalar")
    require(value == unicodedata.normalize("NFC", value), f"{label}: not NFC")
    require(len(value.encode("utf-8")) <= limit, f"{label}: UTF-8 byte limit exceeded")
    return value


def unique_items(values, pattern, label, minimum=0, maximum=64):
    require(type(values) is list and minimum <= len(values) <= maximum, f"invalid {label} count")
    for value in values:
        match(value, pattern, label)
    require(len(set(values)) == len(values), f"duplicate {label}")


def json_object(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), "duplicate JSON key")
    return obj


def no_constant(_):
    raise ValueError("non-JSON numeric constant")


def check_depth(obj, limit, depth=0):
    if isinstance(obj, (dict, list)):
        require(depth < limit, "JSON nesting limit exceeded")
        children = obj.values() if isinstance(obj, dict) else obj
        for child in children:
            check_depth(child, limit, depth + 1)
    elif isinstance(obj, str):
        plain(obj, MAX_MANIFEST, "JSON string", empty=True)


def parse_json(data, limit, *, max_depth=MAX_DEPTH):
    require(0 < len(data) <= limit, "JSON byte limit exceeded")
    try:
        obj = json.loads(data.decode("utf-8"), object_pairs_hook=json_object, parse_constant=no_constant)
        check_depth(obj, max_depth)
    except (UnicodeError, RecursionError) as exc:
        raise ValueError("invalid UTF-8 or JSON nesting") from exc
    return obj


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encode_json(obj):
    return (json.dumps(obj, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode("utf-8")


def fat_component(value):
    match(value, r"[A-Za-z0-9][A-Za-z0-9.-]{0,63}", "FAT path component")
    stem = value.split(".", 1)[0].upper()
    require(not value.endswith(".") and not re.fullmatch(r"CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]", stem),
            f"FAT-unsafe path component: {value}")
    return value


def read_asset(root, rel, limit):
    # Call sites construct every path from literals or validated ASCII components.
    require(len(("/bushuo/" + rel).encode("ascii")) <= 127, "SD path exceeds 127 bytes")
    path = root
    for part in rel.split("/"):
        path = path / fat_component(part)
        require(not path.is_symlink(), f"{rel}: symlink is not an SD asset")
    require(path.is_file(), f"{rel}: missing or not a regular file")
    with path.open("rb") as f:
        data = f.read(limit + 1)
    require(len(data) <= limit, f"{rel}: byte limit exceeded")
    return data


def jsonl(data, maximum):
    """Yield exact byte offsets and lengths for LF-terminated UTF-8 objects."""
    require(not data or data.endswith(b"\n"), "JSONL must end in LF")
    offset, n = 0, 0
    while offset < len(data):
        end = data.index(b"\n", offset)
        line = data[offset:end]
        require(line.startswith(b"{") and line.endswith(b"}") and b"\r" not in line,
                "expected a JSON object with no padding and an LF terminator")
        n += 1
        require(n <= maximum, "JSONL count limit exceeded")
        yield offset, end - offset, parse_json(line, MAX_RECORD)
        offset = end + 1


def make_index(data, maximum):
    seen, rows = set(), []
    for offset, length, record in jsonl(data, maximum):
        id_ = match(record.get("id"), IDENT, "record ID")
        require(id_ not in seen, "duplicate record ID in index source")
        seen.add(id_)
        rows.append(INDEX_ROW.pack(bytes.fromhex(id_), offset, length))
    return INDEX_HEADER.pack(INDEX_MAGIC, len(rows), hashlib.sha256(data).digest()) + b"".join(rows)


def validate_index(index, source, maximum):
    # Exact equivalence also rejects gaps, overlap, overflow, trailing bytes,
    # reordered rows, wrong IDs/offsets/lengths and a stale source digest.
    require(index == make_index(source, maximum), "index differs from exact JSONL byte index")


def review(obj, revision, required):
    fields(obj, {"status", "reviewer", "date", "content_revision"})
    require(obj["content_revision"] == revision, "review is for a different content revision")
    if obj["status"] == "candidate":
        require(not required and obj["reviewer"] is None and obj["date"] is None,
                "candidate review must have no sign-off; independent sign-off required for approved content")
    else:
        require(obj["status"] == "approved", "unknown review status")
        plain(obj["reviewer"], 100, "reviewer")
        match(obj["date"], r"[0-9]{4}-[0-9]{2}-[0-9]{2}", "review date")
        dt.date.fromisoformat(obj["date"])


def validate_record(obj, kind, revision, required):
    vocab = kind == "vocabulary"
    fields(obj, VOCAB_FIELDS if vocab else EXAMPLE_FIELDS, ("grammar_note",) if vocab else ())
    match(obj["id"], IDENT, "item ID")
    hanzi = plain(obj["hanzi"], 512, "hanzi")
    if vocab:
        require(len(hanzi) <= 12 and all(map(is_han, hanzi)), "invalid vocabulary Hanzi length or scalar")
        require(type(obj["character_codepoints"]) is list
                and all(type(c) is int for c in obj["character_codepoints"])
                and obj["character_codepoints"] == list(map(ord, hanzi)), "Hanzi codepoints differ")
        match(obj["lexeme_id"], IDENT, "lexeme ID")
        match(obj["sense_id"], IDENT, "sense ID")
        plain(obj["meaning_en"], 256, "English meaning")
        unique_items(obj["example_ids"], IDENT, "linked example")
        if "grammar_note" in obj:
            note = obj["grammar_note"]
            fields(note, {"text", "source_refs", "review"})
            plain(note["text"], 768, "grammar note")
            unique_items(note["source_refs"], IDENT, "note source", 1, 8)
            review(note["review"], revision, required)
    else:
        plain(obj["translation_en"], 256, "English translation")
        unique_items(obj["vocabulary_ids"], IDENT, "linked vocabulary", 1)
    pinyin = plain(obj["pinyin_display"], 160 if vocab else 512, "display pinyin")
    require(pinyin == render_pinyin(hanzi, obj["pinyin_syllables"], obj["pinyin_suffix"]),
            "display pinyin differs from aligned syllables")
    unique_items(obj["source_refs"], IDENT, "item source", 1, 8)
    review(obj["review"], revision, required)
    return obj


def load_content(blobs, manifest):
    required = manifest["editorial_status"] == "approved"
    content = {}
    for kind, maximum in INDEX_SPECS.items():
        records = []
        for _, _, obj in jsonl(blobs[kind], maximum):
            try:
                records.append(validate_record(obj, kind, manifest["revision"], required))
            except ValueError as exc:
                raise ValueError(f"{kind} row {len(records) + 1}: {exc}") from exc
        content[kind] = records
    return content


def record_identity(obj):
    return (obj["lexeme_id"], obj["sense_id"], obj["hanzi"], tuple(
        (t["base"], t["tone"], t["erhua"], t["start"], t["end"]) for t in obj["pinyin_syllables"]))


def validate_relationships(content):
    vocab, examples = content["vocabulary"], content["examples"]
    all_ids = [o["id"] for o in vocab + examples]
    require(len(set(all_ids)) == len(all_ids), "duplicate item IDs")
    lexemes, senses, identities = {}, {}, set()
    vlinks = set()
    for o in vocab:
        lex, sense, hanzi, *_ = record_identity(o)
        require(lexemes.setdefault(lex, hanzi) == hanzi, "one lexeme ID has multiple written forms")
        sense_identity = (lex, o["meaning_en"])
        require(senses.setdefault(sense, sense_identity) == sense_identity,
                "sense ID reused with a different lexeme or gloss")
        identity = record_identity(o)
        require(identity not in identities, "duplicate vocabulary identity")
        identities.add(identity)
        vlinks.update((o["id"], eid) for eid in o["example_ids"])
    elinks = {(vid, e["id"]) for e in examples for vid in e["vocabulary_ids"]}
    require(vlinks == elinks, "missing, dangling or asymmetric vocabulary/example links")
    require(not set(all_ids) & (lexemes.keys() | senses.keys())
            and not lexemes.keys() & senses.keys(), "item, lexeme and sense ID classes must be disjoint")


def validate_attribution(data, content, manifest):
    expected = {}
    for o in content["vocabulary"] + content["examples"]:
        for ref in o["source_refs"] + o.get("grammar_note", {}).get("source_refs", []):
            expected.setdefault(ref, set()).add(o["id"])
    for slot, obj in manifest["fonts"].items():
        expected.setdefault(obj["source_ref"], set()).add(slot)
    kinds = {}
    license_ids = {x["id"] for x in manifest["licenses"]}
    for _, _, o in jsonl(data, 1024):
        fields(o, ATTR_FIELDS)
        id_ = match(o["id"], IDENT, "attribution ID")
        require(id_ in expected and id_ not in kinds, "unknown, duplicate or unused attribution ID")
        require(o["kind"] in ("dictionary", "sentence", "translation", "note", "font"),
                "invalid attribution kind")
        match(o["source_url"], r"https://[^\s]+", "attribution URL")
        for key in ("source_identifier", "source_version", "author", "modifications"):
            plain(o[key], 512, key)
        match(o["license"], LICENSE_ID, "attribution license")
        require(o["license"] in license_ids, "attribution license has no bundled notice")
        unique_items(o["affected_ids"], rf"(?:{IDENT}|card|body)", "affected ID", 1, 576)
        require(set(o["affected_ids"]) == expected[id_], "attribution affected IDs differ from record references")
        require((o["kind"] == "font") == bool(set(o["affected_ids"]) & set(FONTS)),
                "font attribution must refer only to fonts")
        kinds[id_] = o["kind"]
    require(kinds.keys() == expected.keys(), "missing attribution record")
    for o in content["vocabulary"]:
        require({kinds[ref] for ref in o["source_refs"]} == {"dictionary"},
                "vocabulary requires lexical attribution")
        if "grammar_note" in o:
            require("note" in {kinds[ref] for ref in o["grammar_note"]["source_refs"]},
                    "grammar note requires its own attribution")
    for o in content["examples"]:
        roles = {kinds[ref] for ref in o["source_refs"]}
        require({"sentence", "translation"} <= roles <= {"sentence", "translation", "dictionary"},
                "example requires distinct sentence and translation attribution")


def glyph_sets(content, title):
    card = set(TITLE)
    body = set(TITLE + title + PINYIN_GLYPHS)
    for o in content["vocabulary"]:
        card.update(o["hanzi"])
        body.update(o["hanzi"] + o["pinyin_display"] + o["meaning_en"] + o.get("grammar_note", {}).get("text", ""))
    for o in content["examples"]:
        body.update(o["hanzi"] + o["pinyin_display"] + o["translation_en"])
    return {"card": card, "body": body}


def validate_meta(obj):
    integer(obj["schema_version"], 1, 1, "schema version")
    fat_component(match(obj["pack_id"], SLUG, "pack ID"))
    match(obj["revision"], REVISION, "revision")
    match(obj["progress_namespace"], IDENT, "progress namespace")
    require(obj["language"] == "zh-Hans" and obj["coverage_claim"] == "curated-prototype",
            "expected simplified Chinese and a curated prototype coverage claim")
    integer(obj["requires_engine_schema"], 1, 1, "engine schema")
    plain(obj["title"], 96, "pack title")
    require(obj["editorial_status"] in ("candidate", "approved"), "unknown editorial status")


def pack_path(obj):
    return f"packs/{obj['pack_id']}/{obj['revision']}"


def asset_info(path, data):
    return {"path": path, "bytes": len(data), "sha256": sha(data)}


def validate_manifest(obj):
    fields(obj, META | {"counts", "files", "fonts", "licenses"})
    validate_meta(obj)
    fields(obj["counts"], set(INDEX_SPECS))
    fields(obj["files"], set(ASSETS))
    fields(obj["fonts"], set(FONTS))
    for kind, maximum in INDEX_SPECS.items():
        integer(obj["counts"][kind], 1 if kind == "vocabulary" else 0, maximum, f"{kind} count")
    require(type(obj["licenses"]) is list and 1 <= len(obj["licenses"]) <= 8, "invalid license count")
    seen = set()
    entries = {}
    for key, (path, cap) in ASSETS.items():
        entries[key] = (obj["files"][key], path, cap, set())
    for key, (path, pt, _, _) in FONTS.items():
        info = obj["fonts"][key]
        require(isinstance(info, dict), "invalid font descriptor")
        integer(info.get("point_size"), pt, pt, "font point size")
        match(info.get("source_ref"), IDENT, "font attribution ID")
        entries[key] = (info, path, 1024 * KIB, {"point_size", "source_ref"})
    for item in obj["licenses"]:
        require(isinstance(item, dict), "invalid license descriptor")
        id_ = match(item.get("id"), LICENSE_ID, "license ID")
        require(id_.casefold() not in seen, "duplicate license ID")
        seen.add(id_.casefold())
        path = license_path(item.get("path"))
        key = f"license:{id_}"
        entries[key] = (item, path, MAX_LICENSE, {"id"})
    paths = set()
    for info, path, cap, extra in entries.values():
        fields(info, {"path", "bytes", "sha256"} | extra)
        require(info["path"] == path and path.casefold() not in paths, "unexpected or duplicate asset path")
        paths.add(path.casefold())
        require(len(f"/bushuo/{pack_path(obj)}/{path}") <= 127, "SD path exceeds 127 bytes")
        integer(info["bytes"], 0 if path == "examples.jsonl" else 1, cap, f"{path} size")
        match(info["sha256"], HASH, "asset hash")
    return entries


def license_path(value):
    path = match(value, r"licenses/[A-Za-z0-9][A-Za-z0-9.-]{0,63}", "license path")
    fat_component(path.split("/", 1)[1])
    return path


def verify_pack(manifest, blobs, require_reviewed=False):
    entries = validate_manifest(manifest)
    require(not require_reviewed or manifest["editorial_status"] == "approved", "pack is editorially pending")
    for key, (info, path, _, _) in entries.items():
        data = blobs[key]
        require(len(data) == info["bytes"] and sha(data) == info["sha256"], f"{path}: size or SHA-256 mismatch")
    content = load_content(blobs, manifest)
    for kind, maximum in INDEX_SPECS.items():
        validate_index(blobs[kind + "_index"], blobs[kind], maximum)
        require(len(content[kind]) == manifest["counts"][kind], f"{kind}: manifest count mismatch")
    validate_relationships(content)
    validate_attribution(blobs["attribution"], content, manifest)
    needed = glyph_sets(content, manifest["title"])
    glyphs = {}
    for key, (path, _, width, height) in FONTS.items():
        try:
            glyphs[key] = check_font(blobs[key], needed[key], width, height)
        except ValueError as exc:
            raise ValueError(f"{path}: {exc}") from exc
    return content, glyphs


def make_pack(source):
    config = parse_json(read_asset(source, "pack.json", MAX_MANIFEST), MAX_MANIFEST)
    fields(config, META | {"font_source_ref", "licenses"})
    validate_meta(config)
    manifest = {key: config[key] for key in META}
    require(type(config["licenses"]) is dict and 1 <= len(config["licenses"]) <= 8, "invalid source licenses")
    blobs = {key: read_asset(source, path, cap) for key, (path, cap) in ASSETS.items()
             if not key.endswith("_index")}
    for key, maximum in INDEX_SPECS.items():
        blobs[key + "_index"] = make_index(blobs[key], maximum)
    manifest["counts"] = {key: INDEX_HEADER.unpack_from(blobs[key + "_index"])[1] for key in INDEX_SPECS}
    manifest["files"] = {key: asset_info(path, blobs[key]) for key, (path, _) in ASSETS.items()}
    manifest["fonts"] = {}
    for key, (path, pt, _, _) in FONTS.items():
        blobs[key] = read_asset(source, path, 1024 * KIB)
        manifest["fonts"][key] = asset_info(path, blobs[key]) | {
            "point_size": pt, "source_ref": config["font_source_ref"]
        }
    manifest["licenses"] = []
    for id_, path in sorted(config["licenses"].items()):
        match(id_, LICENSE_ID, "license ID")
        license_path(path)
        data = read_asset(source, path, MAX_LICENSE)
        blobs[f"license:{id_}"] = data
        manifest["licenses"].append({"id": id_} | asset_info(path, data))
    return manifest, blobs


def read_pack(root, *, with_digest=False):
    pointer = parse_json(read_asset(root, "active.json", MAX_POINTER), MAX_POINTER)
    fields(pointer, {"pack_id", "revision", "manifest_sha256"})
    match(pointer["pack_id"], SLUG, "pack ID")
    match(pointer["revision"], REVISION, "revision")
    match(pointer["manifest_sha256"], HASH, "manifest hash")
    rel = pack_path(pointer)
    raw = read_asset(root, f"{rel}/manifest.json", MAX_MANIFEST)
    require(sha(raw) == pointer["manifest_sha256"], "active pointer manifest SHA-256 mismatch")
    manifest = parse_json(raw, MAX_MANIFEST)
    entries = validate_manifest(manifest)
    require(all(manifest[k] == pointer[k] for k in ("pack_id", "revision")), "active pointer and manifest differ")
    blobs = {key: read_asset(root, f"{rel}/{path}", cap) for key, (_, path, cap, _) in entries.items()}
    return (manifest, blobs, pointer["manifest_sha256"]) if with_digest else (manifest, blobs)


def history_entry(content, manifest, manifest_digest):
    claims = {role: {} for role in CLAIM_LIMITS}
    for obj in content["vocabulary"]:
        lexeme, sense, hanzi, reading = record_identity(obj)
        claims["lexeme"][lexeme] = sha(encode_json(hanzi))
        claims["sense"][sense] = sha(encode_json([lexeme, obj["meaning_en"]]))
        claims["vocabulary"][obj["id"]] = sha(encode_json([lexeme, sense, hanzi, reading]))
    for obj in content["examples"]:
        claims["example"][obj["id"]] = sha(encode_json(obj["hanzi"]))
    return {k: manifest[k] for k in ("pack_id", "revision", "progress_namespace", "editorial_status")} | {
        "manifest_sha256": manifest_digest, "claims": claims
    }


def check_history_checkpoints(ledger, *, proposal=False):
    """A proposal may extend the accepted prefix. Release may use only the pinned head."""
    revisions = list(ledger.revisions.values())
    count, _ = HISTORY_CHECKPOINTS[-1]
    require(len(revisions) >= count, "pack history is truncated")
    for length, digest in HISTORY_CHECKPOINTS:
        require(sha(encode_json(revisions[:length])) == digest, "pack history checkpoint digest mismatch")
    if proposal:
        require(len(revisions) > count, "history proposal does not append a new revision")
    else:
        require(len(revisions) == count, "pack history contains unapproved appends")


class PackHistory:
    """Index the complete history, including claims for retired items."""

    def __init__(self, ledger):
        fields(ledger, {"schema_version", "revisions"})
        integer(ledger["schema_version"], 1, 1, "history schema version")
        require(type(ledger["revisions"]) is list, "invalid history revision list")
        self.revisions = {}
        self.namespaces = {}
        self.packs = {}
        self.claims = {}
        self.reverse = {}
        self.candidate_senses = {}
        self.approved_senses = {}
        for entry in ledger["revisions"]:
            self.add(entry)

    def sense_head(self, id_, status):
        if status == "approved" and id_ in self.approved_senses:
            return self.approved_senses[id_]
        return self.candidate_senses.get(id_)

    def correction_effects(self, entry):
        """Prove the old and new claims match an explicit review record."""
        corrections = entry.get("corrections", [])
        require(type(corrections) is list and len(corrections) <= CLAIM_LIMITS["sense"],
                "invalid correction list")
        result = {}
        for correction in corrections:
            fields(correction, {"item_id", "lexeme_id", "sense_id", "hanzi", "reading",
                                "old_meaning_en", "new_meaning_en", "from_revision", "revision", "review"})
            item, lexeme, sense = (match(correction[key], IDENT, key)
                                   for key in ("item_id", "lexeme_id", "sense_id"))
            hanzi = plain(correction["hanzi"], 48, "correction Hanzi")
            reading = correction["reading"]
            require(type(reading) is list, "invalid correction reading")
            old = plain(correction["old_meaning_en"], 256, "old gloss")
            new = plain(correction["new_meaning_en"], 256, "new gloss")
            require(old != new and sense not in result, "no-op or duplicate sense correction")
            source = match(correction["from_revision"], REVISION, "correction source revision")
            require(correction["revision"] == entry["revision"], "correction targets a different revision")
            evidence = correction["review"]
            fields(evidence, {"reviewer", "date", "evidence", "decision"})
            require(evidence["decision"] == "same-taught-sense", "correction needs a same-taught-sense decision")
            plain(evidence["reviewer"], 100, "correction reviewer")
            dt.date.fromisoformat(match(evidence["date"], r"[0-9]{4}-[0-9]{2}-[0-9]{2}", "correction review date"))
            plain(evidence["evidence"], 512, "correction review evidence")
            item_hash = sha(encode_json([lexeme, sense, hanzi, reading]))
            old_hash, new_hash = (sha(encode_json([lexeme, gloss])) for gloss in (old, new))
            name = entry["pack_id"]
            prior = self.revisions.get((name, source))
            require(self.sense_head(sense, entry["editorial_status"]) == (old_hash, source) and prior is not None,
                    "correction source revision or old gloss does not match the current recorded sense")
            require(prior["claims"]["vocabulary"].get(item) == item_hash
                    and entry["claims"]["vocabulary"].get(item) == item_hash,
                    "correction must keep the existing item, written form and reading")
            require(entry["claims"]["sense"].get(sense) == new_hash,
                    "correction new gloss does not match the target revision")
            result[sense] = new_hash
        return result

    def check(self, entry):
        fields(entry, {"pack_id", "revision", "progress_namespace", "editorial_status",
                       "manifest_sha256", "claims"}, {"corrections"})
        name = fat_component(match(entry["pack_id"], SLUG, "history pack ID"))
        revision = match(entry["revision"], REVISION, "history revision")
        namespace = match(entry["progress_namespace"], IDENT, "history namespace")
        match(entry["manifest_sha256"], HASH, "history manifest hash")
        require(entry["editorial_status"] in ("candidate", "approved"), "invalid history editorial status")
        require(self.namespaces.get(namespace, name) == name, "progress namespace reused by another pack")
        require(self.packs.get(name, namespace) == namespace, "existing pack changed progress namespace")
        existing = self.revisions.get((name, revision))
        require(existing is None or existing == entry, "same pack revision changed; assign a new revision")
        if existing is not None:
            return True
        fields(entry["claims"], set(CLAIM_LIMITS))
        seen = set()
        for role, limit in CLAIM_LIMITS.items():
            ids = entry["claims"][role]
            require(type(ids) is dict and (role != "vocabulary" or ids)
                    and len(ids) <= limit, f"invalid history {role} claims")
            reverse = {}
            for id_, fingerprint in ids.items():
                match(id_, IDENT, "history claim ID")
                match(fingerprint, HASH, "history claim hash")
                require(id_ not in seen, "ID claims overlap roles within revision")
                seen.add(id_)
                identity = (name, role, fingerprint)
                prior = self.claims.get(id_, identity)
                require(prior[:2] == identity[:2] and (role == "sense" or prior == identity),
                        f"{role} ID {id_} reused for a changed identity or pack")
                prior_id = self.reverse.get(identity, reverse.setdefault(identity, id_))
                require(prior_id == id_, f"unchanged {role} identity assigned a new ID")
        corrections = self.correction_effects(entry)
        for id_, fingerprint in entry["claims"]["sense"].items():
            head = self.sense_head(id_, entry["editorial_status"])
            require(head is None or head[0] == fingerprint or corrections.get(id_) == fingerprint,
                    f"sense ID {id_} reused for a changed gloss without a reviewed correction")
        return False

    def add(self, entry):
        require(not self.check(entry), "duplicate revision in pack history")
        name, namespace = entry["pack_id"], entry["progress_namespace"]
        self.revisions[(name, entry["revision"])] = entry
        self.namespaces[namespace] = name
        self.packs[name] = namespace
        for role, claims in entry["claims"].items():
            for id_, fingerprint in claims.items():
                identity = (name, role, fingerprint)
                self.claims[id_] = identity
                self.reverse[identity] = id_
                if role == "sense":
                    head = (fingerprint, entry["revision"])
                    self.candidate_senses[id_] = head
                    if entry["editorial_status"] == "approved":
                        self.approved_senses[id_] = head

    def encode(self):
        ledger = {"schema_version": 1, "revisions": list(self.revisions.values())}
        raw = (json.dumps(ledger, indent=2, sort_keys=True) + "\n").encode("utf-8")
        require(len(raw) <= MAX_HISTORY, "history exceeds size limit")
        return raw


def read_history(path):
    with path.open("rb") as file:
        raw = file.read(MAX_HISTORY + 1)
    return PackHistory(parse_json(raw, MAX_HISTORY, max_depth=MAX_HISTORY_DEPTH))


def read_corrections(path):
    with path.open("rb") as file:
        raw = file.read(MAX_HISTORY + 1)
    corrections = parse_json(raw, MAX_HISTORY)
    require(type(corrections) is list and corrections, "expected a nonempty correction list")
    return corrections


def entry_for(history, content, manifest, digest, corrections_path=None):
    entry = history_entry(content, manifest, digest)
    prior = history.revisions.get((entry["pack_id"], entry["revision"]), {})
    if corrections_path:
        entry["corrections"] = read_corrections(corrections_path)
    elif "corrections" in prior:
        entry["corrections"] = prior["corrections"]
    return entry


def write_pack(root, manifest, blobs):
    raw = encode_json(manifest)
    require(len(raw) <= MAX_MANIFEST, "manifest exceeds 8 KiB")
    root.mkdir(parents=False, exist_ok=False)
    path = root / pack_path(manifest)
    path.mkdir(parents=True)
    for key, (_, rel, _, _) in validate_manifest(manifest).items():
        dest = path / rel
        dest.parent.mkdir(exist_ok=True)
        with dest.open("xb") as f:
            f.write(blobs[key])
    with (path / "manifest.json").open("xb") as f:
        f.write(raw)
    with (root / "active.json").open("xb") as f:
        f.write(encode_json({"pack_id": manifest["pack_id"], "revision": manifest["revision"],
                             "manifest_sha256": sha(raw)}))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    append = sub.add_parser("history-check-append", help="check an unapproved proposal against all pinned prefixes")
    append.add_argument("path", type=Path, help="proposed history file")
    for name in ("build", "validate", "history-record"):
        command = sub.add_parser(name)
        command.add_argument("path", type=Path, help="source directory for build; SD bushuo root for validate")
        if name == "build":
            command.add_argument("output", type=Path, help="new SD bushuo root")
        if name == "history-record":
            command.add_argument("output", type=Path, help="new history file for owner review")
        command.add_argument("--history", type=Path, help="disposable host history; forbidden for release checks")
        command.add_argument("--previous", type=Path, help="previous verified pack root for identity checks")
        if name == "validate":
            command.add_argument("--require-reviewed", action="store_true", help="validate release against pinned history")
        else:
            command.add_argument("--corrections", type=Path, help="review evidence for a proposed append")
    args = parser.parse_args(argv)
    try:
        if args.action == "history-check-append":
            check_history_checkpoints(read_history(HISTORY_PATH))
            proposed = read_history(args.path)
            check_history_checkpoints(proposed, proposal=True)
            revisions = list(proposed.revisions.values())
            print(json.dumps({"verification": "proposal-only", "count": len(revisions),
                              "prefix_sha256": sha(encode_json(revisions))}, sort_keys=True))
            return 0
        release = getattr(args, "require_reviewed", False)
        require(not release or (args.history is None and args.previous is None),
                "release validation forbids --history and --previous overrides")
        history = read_history(args.history if args.history is not None else HISTORY_PATH)
        if args.history is None:
            check_history_checkpoints(history)
        if args.action == "build":
            manifest, blobs = make_pack(args.path)
            digest = sha(encode_json(manifest))
        else:
            manifest, blobs, digest = read_pack(args.path, with_digest=True)
        content, glyphs = verify_pack(manifest, blobs, release)
        entry = entry_for(history, content, manifest, digest, getattr(args, "corrections", None))
        recorded = history.check(entry)
        if args.previous:
            old_m, old_blobs, old_digest = read_pack(args.previous, with_digest=True)
            old, _ = verify_pack(old_m, old_blobs)
            prior = entry_for(history, old, old_m, old_digest)
            if not history.check(prior):
                history.add(prior)
            history.check(entry)
        if args.action == "history-record":
            require(not args.previous, "record the prior revision separately before adding another")
            history.add(entry)
            raw = history.encode()
            with args.output.open("xb") as file:
                file.write(raw)
            print(f"Recorded {entry['pack_id']} {entry['revision']} in {args.output}")
            return 0
        if release:
            require(recorded, "approved revision must be in the authoritative pack history")
        if args.action == "build":
            write_pack(args.output, manifest, blobs)
    except (ValueError, OSError, TypeError) as exc:
        print(f"Pack rejected: {exc}", file=sys.stderr)
        return 1
    print(json.dumps({"pack_id": manifest["pack_id"], "revision": manifest["revision"],
                      "verification": "release" if release else "host",
                      "editorial_status": manifest["editorial_status"], "counts": manifest["counts"],
                      "glyphs": glyphs, "asset_bytes": {k: len(v) for k, v in blobs.items()}}, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
