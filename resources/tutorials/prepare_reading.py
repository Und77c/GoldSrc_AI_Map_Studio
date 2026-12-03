"""Prepare a local reading cache from existing TWHL markdown and THE303 text snapshots.
No downloads or executable content. The distributable index contains terms and short locators.
"""
import argparse
from collections import Counter
import hashlib
import json
import math
import os
from pathlib import Path
import re
import tempfile

HERE = Path(__file__).resolve().parent
WORDS = re.compile(r"[a-z][a-z0-9_]{2,}", re.I)
STOP = set("the this that with from have will your into then which what them they there these those should could when only each can use you are and for our you map maps tutorial image using click about make next just very like want some now all more not its also first part here need one back see file will used also after how page create".split())


def write_atomically(target, content):
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as out:
        temporary = Path(out.name)
        try:
            out.write(content)
        except BaseException:
            out.close()
            temporary.unlink(missing_ok=True)
            raise
    try:
        os.replace(temporary, target)
    finally:
        temporary.unlink(missing_ok=True)


def paragraphs(source):
    source = re.sub(r"!\[[^\]\n]*\]\([^\n)]*\)", " ", source)
    source = re.sub(r"\[([^\]\n]+)\]\(https?://[^\n)]*\)", r"\1", source)
    source = re.sub(r"https?://\S+", "", source)
    blocks = []
    for line in re.split(r"\n\s*\n|\n(?=\s*\d+[.)])", source):
        clean = " ".join(line.split()).strip("#* `")
        if clean:
            blocks.append(clean)
    return blocks


def terms(text):
    return [s for s in WORDS.findall(text.lower()) if s not in STOP]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--twhl-cache", required=True, type=Path, help="directory containing articles.json and cached markdown")
    parser.add_argument("--the303-cache", required=True, type=Path, help="directory containing source JSON snapshots")
    parser.add_argument("--destination", required=True, type=Path, help="private, per-user reading directory")
    parser.add_argument("--index", type=Path, help="maintainer only: regenerate the distributable source index")
    args = parser.parse_args()
    twhl = json.loads((args.twhl_cache / "articles.json").read_text("utf-8"))
    other = {}
    for file in sorted(args.the303_cache.glob("*.json")):
        obj = json.loads(file.read_text("utf-8"))
        if obj.get("url", "").startswith("https://www.the303.org/tutorials/"):
            other[obj["url"]] = obj
    refs = [r for r in json.loads((HERE / "catalog.json").read_text("utf-8"))["references"]
            if r["site"] in ("TWHL", "THE303")]
    articles = {}
    frequency = Counter()
    for ref in refs:
        url = ref["url"]
        if ref["site"] == "TWHL":
            filename = Path(twhl[url]["cache"]).name
            if not re.fullmatch(r"[a-f0-9]{16}\.md", filename):
                raise ValueError("unexpected cache filename: " + url)
            raw = (args.twhl_cache / filename).read_text("utf-8")
        else:
            raw = other[url]["text"]
        blocks = paragraphs(raw)
        if not blocks or len(raw.encode()) > 2_000_000:
            raise ValueError("empty or oversized article: " + url)
        body = "\n\n".join(blocks).encode()
        counts = Counter(terms(" ".join(blocks)))
        articles[url] = blocks, body, counts
        frequency.update(counts.keys())
    index = {}
    for url, (blocks, body, counts) in articles.items():
        def weight(term):
            return (1 + math.log(counts[term])) * math.log(1 + len(refs) / frequency[term])
        keywords = sorted(counts, key=lambda t: (-weight(t), t))[:28]
        useful = [(i, b) for i, b in enumerate(blocks) if len(b.split()) >= 8]
        number, paragraph = max(useful or list(enumerate(blocks)),
                                key=lambda pair: len(set(terms(pair[1])) & set(keywords[:12])) / max(1, math.log2(len(pair[1])+1)))
        digest = hashlib.sha256(body).hexdigest()
        index[url] = {"sha256": digest, "terms": keywords, "paragraph": number + 1,
                      "excerpt": " ".join(paragraph.split()[:18])[:240]}
    bundled = json.loads((HERE / "reading.json").read_text("utf-8"))
    if not args.index and any(bundled.get(url) != meta for url, meta in index.items()):
        raise ValueError("source versions differ from the installed tutorial index")
    for url, (_, body, _) in articles.items():
        target = args.destination / (index[url]["sha256"] + ".txt")
        if not target.is_file() or target.read_bytes() != body:
            write_atomically(target, body)
    if args.index:
        bundled.update(index)
        write_atomically(args.index, (json.dumps(bundled, ensure_ascii=False, indent=2) + "\n").encode())
    print(len(index), "sources;", sum(len(body) for _, body, _ in articles.values()), "bytes")


if __name__ == "__main__":
    main()
