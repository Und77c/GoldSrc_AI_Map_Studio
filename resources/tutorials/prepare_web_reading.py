"""Import saved HTML for the additional reading guides. Requires beautifulsoup4."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

from bs4 import BeautifulSoup
from prepare_reading import HERE, terms, write_atomically

# Reviewed opening phrases locate useful offline excerpts across minor layout changes.
EXCERPT_START = {
    "blockout": "The goal is to prototype", "playtest": "A playtest is when",
    "errors": "In Half-Life, brushes are required", "rspeeds": "Seeing too much.",
    "entities": "There are two types of entities", "svindex": "Game Triggering System",
    "svtrigger": "Use-type: Tells", "svnodes": "A node is a",
    "svdoors": "Doors are moving brushes", "svsurvive": "This tells the map to load",
}

def extract(html, site):
    soup = BeautifulSoup(html, "html.parser")
    selectors = {"The Level Design Book": "[data-content-ref-root]",
                 "Valve Hammer Editor 3.4": ".legacy-content",
                 "Sven Co-op Wiki": ".mw-parser-output",
                 "ZHLT": "body", "Tommy14": "body"}
    root = soup.select_one(selectors[site])
    if root is None:
        raise ValueError(f"Unrecognised article layout for {site}")
    for el in root.select("script,style,nav,noscript,figure,img,button,iframe,form,#toc,.mw-editsection"):
        el.decompose()
    # Preserve inline entity names and parameters. Break at structural elements,
    # including the old manuals' line breaks and the wiki index's list items.
    for el in root.find_all(["p", "li", "h1", "h2", "h3", "h4", "br", "dt", "dd", "pre", "tr"]):
        el.insert_before("\ue000")
        el.insert_after("\ue000")
    blocks = [" ".join(b.split()) for b in root.get_text(" ", strip=True).split("\ue000")]
    return [b for b in blocks if b and b.lower() not in
            {"previous page", "next page", "back to top", "back to the index"}]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--html", type=Path, required=True, help="saved <guide id>.html files")
    parser.add_argument("--destination", type=Path, required=True, help="private article text directory")
    parser.add_argument("--index", type=Path, help="maintainer: write an updated reading index")
    args = parser.parse_args()
    catalog = json.loads((HERE / "catalog.json").read_text("utf-8"))
    index = json.loads((HERE / "reading.json").read_text("utf-8"))
    bodies = {}
    for guide in catalog["articles"]:
        if guide["site"] in ("TWHL", "THE303"):
            continue
        html = (args.html / (guide["id"] + ".html")).read_bytes()
        blocks = extract(html, guide["site"])
        if len(blocks) < 3:
            raise ValueError("Missing article text: " + guide["url"])
        body = "\n\n".join(blocks).encode()
        digest = hashlib.sha256(body).hexdigest()
        url = guide["url"]
        if not args.index and digest != index[url]["sha256"]:
            raise ValueError("Article version differs: " + url)
        if args.index:
            counts = Counter(terms(" ".join(blocks)))
            keywords = [word for word, _ in counts.most_common(28)]
            i, passage = next((i, b) for i, b in enumerate(blocks)
                              if b.startswith(EXCERPT_START[guide["id"]]))
            index[url] = {"sha256": digest, "terms": keywords, "paragraph": i + 1,
                          "excerpt": " ".join(passage.split()[:16])[:240]}
        bodies[digest] = body
    for digest, body in bodies.items():
        write_atomically(args.destination / (digest + ".txt"), body)
    if args.index:
        write_atomically(args.index, (json.dumps(index, ensure_ascii=False, indent=2) + "\n").encode())
    print(len(bodies), "articles;", sum(map(len, bodies.values())), "bytes")


if __name__ == "__main__":
    main()
