"""Build a personal offline reader from existing article snapshots and their illustrations."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import re
from threading import local
from time import sleep
from urllib.parse import urljoin, urlsplit

from bs4 import BeautifulSoup
from PIL import Image
import requests

from prepare_reading import HERE, write_atomically

# Some wiki file names contain balanced parentheses (for example a dialog name).
IMAGE = re.compile(r"!\[([^\]\n]*)\]\(((?:[^()\n]|\((?:[^()\n]|\([^()\n]*\))*\))+)\)")
NOT_FOUND = "111737fac2da87a77f84643c06a7df5d7f5c280bf6f68d7fe1f654af13ff1e0d"
HOSTS = {"twhl.info", "gibshooter.com", "www.gibshooter.com", "lh3.googleusercontent.com",
         "i.imgur.com", "drive.google.com", "www.the303.org", "the303.org", "book.leveldesignbook.com",
         "wiki.svencoop.com", "www.slackiller.com", "thederevtso.github.io", "documentation.help"}
THREAD = local()
MAX_BYTES = 32 * 1024 * 1024


def read_json(file):
    return json.loads(file.read_text("utf-8"))


def save_json(file, value):
    write_atomically(file, json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode())


def html_page(file, site, image):
    soup = BeautifulSoup(file.read_bytes(), "html.parser")
    selectors = {"The Level Design Book": "[data-content-ref-root]", "Valve Hammer Editor 3.4": ".legacy-content",
                 "Sven Co-op Wiki": ".mw-parser-output", "ZHLT": "body", "Tommy14": "body"}
    root = soup.select_one(selectors[site])
    for node in root.select("script,style,iframe,nav,button,form,noscript,#toc,.mw-editsection"):
        node.decompose()
    for node in root.find_all(True):
        if node.name == "img":
            src = node.get("src")
            node.attrs = {"src": image(src), "alt": node.get("alt", "")} if src else {}
        elif node.name in ("p", "h1", "h2", "h3", "h4", "h5", "ul", "ol", "li", "b", "i",
                           "strong", "em", "pre", "code", "br", "hr", "table", "tr", "td", "th",
                           "blockquote", "div", "dl", "dt", "dd", "figure", "figcaption"):
            node.attrs = {}
        else:
            node.unwrap()
    return root.decode_contents()


def fetch(job):
    url, referrer, folder = job
    try:
        if not hasattr(THREAD, "session"):
            THREAD.session = requests.Session()
        session = THREAD.session
        current = url
        for _ in range(5):
            parsed = urlsplit(current)
            if parsed.scheme != "https" or parsed.hostname not in HOSTS or parsed.username or parsed.port not in (None, 443):
                raise ValueError("unsupported illustration origin")
            headers = {"Referer": referrer, "Accept": "image/*,*/*;q=0.8"}
            if parsed.hostname in {"www.the303.org", "the303.org"}:
                headers["User-Agent"] = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/131.0 Safari/537.36"
            with session.get(current, timeout=(5, 12), stream=True, allow_redirects=False, headers=headers) as res:
                if res.is_redirect:
                    current = urljoin(current, res.headers["Location"])
                    continue
                res.raise_for_status()
                data = bytearray()
                for chunk in res.iter_content(65536):
                    data.extend(chunk)
                    if len(data) > MAX_BYTES:
                        raise ValueError("image too large")
                break
        else:
            raise ValueError("too many redirects")
        with Image.open(BytesIO(data)) as im:
            if im.width * im.height > 32_000_000:
                raise ValueError("image dimensions too large")
            im.load()
            if im.format not in ("PNG", "JPEG", "GIF", "BMP"):
                output = BytesIO()
                im.convert("RGBA").save(output, format="PNG")
                data = output.getvalue()
        digest = sha256(data).hexdigest()
        if digest == NOT_FOUND:
            raise ValueError("origin returned its Image Not Found placeholder")
        target = folder / digest
        if not target.exists():
            write_atomically(target, data)
        return url, digest, ""
    except (requests.RequestException, OSError, ValueError, Image.DecompressionBombError) as exc:
        return url, "", str(exc)[:210]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("twhl", "the303", "html", "destination", "work"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--retry-limited", action="store_true",
                        help="slowly retry temporary failures from the last run")
    parser.add_argument("--offline", action="store_true",
                        help="rebuild using saved images and verified archive recoveries only")
    args = parser.parse_args()
    catalog = read_json(HERE / "catalog.json")
    guides = {g["url"]: g for g in catalog["articles"]}
    caches = {"TWHL": (args.twhl, read_json(args.twhl / "articles.json")),
              "THE303": (args.the303, read_json(args.the303 / "manifest.json"))}
    pages, sources = {}, {}
    for ref in catalog["references"]:
        url, site = ref["url"], ref["site"]
        def identify(src):
            link = urljoin(url, src.strip().strip("<>"))
            if link.startswith("http://"):
                link = "https://" + link[7:]
            key = sha256(link.encode()).hexdigest()
            sources.setdefault(key, (link, url))
            return "gams-asset:" + key
        if site in caches:
            folder, manifest = caches[site]
            raw = (folder / Path(manifest[url]["cache"]).name).read_text("utf-8")
            body = IMAGE.sub(lambda m: "![" + m[1] + "](" + identify(m[2]) + ")", raw)
            fmt = "markdown"
        else:
            body = html_page(args.html / (guides[url]["id"] + ".html"), site, identify)
            fmt = "html"
        pages[url] = {"format": fmt, "body": body}
    media = args.destination / "images"
    cache_file = args.work / "image-cache.json"
    cache = read_json(cache_file) if cache_file.exists() else {}
    cache = {u: h for u, h in cache.items() if h != NOT_FOUND}
    recovered = {}
    recovery_file = args.work / "archive-recovery.json"
    if recovery_file.exists():
        for url, record in read_json(recovery_file).items():
            digest = record["digest"]
            if not re.fullmatch("[0-9a-f]{64}", digest):
                raise ValueError("invalid archival image digest")
            image_file = media / digest
            if image_file.is_file() and sha256(image_file.read_bytes()).hexdigest() == digest:
                if not cache.get(url) or cache[url] == digest:
                    cache[url] = digest
                    recovered[sha256(url.encode()).hexdigest()] = record["source"]
    jobs = [(u, ref, media) for u, ref in sources.values()
            if not cache.get(u) or not (media / cache[u]).is_file()]
    errors = {}
    report = args.work / "missing-images.json"
    if args.retry_limited and report.exists():
        errors = {u: e for u, e in read_json(report).items()
                  if "404 Client Error" in e or "Image Not Found placeholder" in e}
        jobs = [job for job in jobs if job[0] not in errors]
    if args.offline:
        previous = read_json(report) if report.exists() else {}
        errors = {u: previous.get(u, "not present in local pack") for u, _, _ in jobs}
        jobs = []
    def retrieve(job):
        if args.retry_limited:
            sleep(0.5)
        return fetch(job)
    with ThreadPoolExecutor(max_workers=1 if args.retry_limited else 4) as pool:
        for i, (url, digest, error) in enumerate(pool.map(retrieve, jobs), 1):
            if digest:
                cache[url] = digest
            else:
                errors[url] = error
            if i % 100 == 0:
                save_json(cache_file, cache)
                print(i, "/", len(jobs), "processed", flush=True)
    save_json(cache_file, cache)
    save_json(report, errors)
    images = {key: cache.get(url, "") for key, (url, _) in sources.items()}
    save_json(args.destination / "tutorial-pages.json", {"version": 1, "pages": pages, "images": images,
                                                        "archivalSources": recovered})
    print(len(pages), "pages;", len(images), "unique image links;", len(errors), "unavailable", flush=True)


if __name__ == "__main__":
    main()
