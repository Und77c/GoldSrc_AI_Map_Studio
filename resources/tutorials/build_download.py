"""Build a versioned offline tutorial ZIP and its pinned release descriptor."""
import argparse
from hashlib import sha256
from html.parser import HTMLParser
import json
import os
import re
from pathlib import Path
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile
from prepare_reading import write_atomically


class IllustrationOrder(HTMLParser):
    def __init__(self):
        super().__init__()
        self.images = []

    def handle_starttag(self, tag, attrs):
        if tag == "img":
            self.images.append(dict(attrs).get("src"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--base-url", required=True)
    args = parser.parse_args()
    root = args.pack
    manifest = json.loads((root / "tutorial-pages.json").read_bytes())
    sources = {u: sha256(p["body"].encode()).hexdigest() for u,p in manifest["pages"].items()}
    entries = ["tutorial-pages.json"]
    for lang in ("zh-CN", "ja", "ko", "ru"):
        name = f"translations/{lang}.json"
        trans = json.loads((root / name).read_bytes())
        if trans.get("language") != lang or trans["sources"] != sources or set(trans["articles"]) != set(sources):
            raise ValueError("translation coverage differs: " + lang)
        for url, html in trans["articles"].items():
            figures = IllustrationOrder()
            figures.feed(html)
            expected = re.findall(r"gams-asset:[0-9a-f]{64}", manifest["pages"][url]["body"])
            if not html.strip() or figures.images != expected:
                raise ValueError(f"missing translation or reordered figure: {lang} {url}")
        entries.append(name)
    for digest in sorted(set(manifest["images"].values()) - {""}):
        if len(digest) != 64 or not all(c in "0123456789abcdef" for c in digest):
            raise ValueError("invalid image name")
        name = "images/" + digest
        if sha256((root / name).read_bytes()).hexdigest() != digest:
            raise ValueError("invalid image: " + name)
        entries.append(name)
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=args.out,delete=False) as file:
        stage = Path(file.name)
    try:
        with ZipFile(stage,"w",ZIP_DEFLATED,compresslevel=1) as archive:
            for name in entries:
                archive.write(root / name, name)
        with ZipFile(stage) as archive:
            if archive.testzip() is not None:
                raise ValueError("ZIP integrity check failed")
        digest = sha256()
        with stage.open("rb") as file:
            for chunk in iter(lambda: file.read(1024*1024), b""):
                digest.update(chunk)
        value = digest.hexdigest()
        name = "GoldSrc-Tutorial-Pages-" + value[:16] + ".zip"
        record = {"url":args.base_url.rstrip("/")+"/"+name, "sha256":value, "bytes":stage.stat().st_size}
        os.replace(stage,args.out/name)
        write_atomically(args.out/"release.json",(json.dumps(record,indent=2)+"\n").encode())
        print(json.dumps(record))
    finally:
        stage.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
