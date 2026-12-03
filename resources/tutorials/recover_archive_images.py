"""Recover referenced Wiki illustrations from the authors' archived tutorial pages."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from io import BytesIO
import json
from pathlib import Path
import re
from threading import local
from urllib.parse import unquote, urljoin, urlsplit
import requests
from requests.adapters import HTTPAdapter
from urllib3.util.retry import Retry
from bs4 import BeautifulSoup
from PIL import Image
from prepare_pages import NOT_FOUND, read_json, save_json, write_atomically, MAX_BYTES

THREAD = local()


def get(address, **kwargs):
    if not hasattr(THREAD, "session"):
        session = requests.Session()
        session.mount("https://", HTTPAdapter(max_retries=Retry(total=2, backoff_factor=0.5,
                                                                status_forcelist=(502, 503, 504))))
        THREAD.session = session
    return THREAD.session.get(address, **kwargs)


def archived(url, date):
    return "https://web.archive.org/web/" + date + "id_/" + url


def nearest(url, date):
    r = get("https://archive.org/wayback/available", params={"url": url, "timestamp": date}, timeout=10)
    r.raise_for_status()
    capture = r.json().get("archived_snapshots", {}).get("closest", {}).get("url", "")
    m = re.match(r"https?://web\.archive\.org/web/(\d+)/(https?://.+)", capture)
    return archived(m[2], m[1]) if m else ""


def run(work, dest):
    missing = read_json(work / "missing-images.json")
    directories = {"Wavelength:_": "thewavelength.net", "Vlatitude_Archive:_": "vlatitude.com"}
    needed = {}
    for url in missing:
        leaf = unquote(urlsplit(url).path.rsplit("/", 1)[-1])
        for prefix, domain in directories.items():
            if leaf.startswith(prefix):
                needed[(domain, leaf[len(prefix):].lower())] = url
    mirrors = work / "source-modding.html"
    if not mirrors.exists():
        res = get("https://www.sourcemodding.com/tutorials/goldsrc/level-design/", timeout=15)
        res.raise_for_status()
        write_atomically(mirrors, res.content)
    index = BeautifulSoup(mirrors.read_bytes(), "html.parser")
    pages = {}
    for tag in index.select("a[href]"):
        href = tag["href"]
        m = re.search(r"(https?://(?:articles\.thewavelength\.net/\d+/|www\.vlatitude\.com/tutorials\.php\?tutID=\d+))$", href)
        if not m: continue
        original = m[1]
        if "vlatitude.com" in original and not re.search(
                r"ladder|alternative rock|lighting|spiral stair|multisource|rotating weapon|seesaw",
                tag.get_text(" ", strip=True), re.I):
            continue
        date = re.search(r"/web/(\d+)/", href)
        pages[original] = date[1] if date else "20060512"

    def page_images(pair):
        original, date = pair
        cached = work / "archive-pages" / (sha256(original.encode()).hexdigest() + ".html")
        try:
            if not cached.exists():
                address = archived(original, date) if len(date) == 14 else nearest(original, date)
                r = get(address or archived(original, date), timeout=14)
                r.raise_for_status()
                write_atomically(cached, r.content)
            soup = BeautifulSoup(cached.read_bytes(), "html.parser")
            links = []
            for tag in soup.select("img[src]"):
                img = urljoin(original, tag["src"])
                domain = (urlsplit(img).hostname or "").removeprefix("www.")
                key = domain, unquote(urlsplit(img).path.rsplit("/", 1)[-1]).lower()
                if key in needed:
                    links.append((needed[key], img, date, original))
            return links
        except (OSError, ValueError):
            return []

    candidates = {}
    with ThreadPoolExecutor(max_workers=5) as pool:
        for links in pool.map(page_images, pages.items()):
            for wiki, img, date, article in links:
                candidates.setdefault(wiki, {})[img] = (date, article)
    print(len(candidates), "missing references located on original tutorial pages", flush=True)
    evidence = {}
    previous = work / "archive-recovery.json"
    if previous.exists(): evidence = read_json(previous)
    def recover(pair):
        wiki, options = pair
        if len(options) != 1 or wiki in evidence: return None
        img, (date, article) = next(iter(options.items()))
        try:
            exact = nearest(img, "20050101" if "wavelength" in img else date)
        except (ValueError, OSError):
            exact = ""
        for address in filter(None, (exact, archived(img, date))):
            try:
                with get(address, stream=True, timeout=12) as r:
                    if not r.ok or not r.headers.get("Content-Type","").startswith("image/"): continue
                    data = bytearray()
                    for chunk in r.iter_content(65536):
                        data.extend(chunk)
                        if len(data) > MAX_BYTES: raise ValueError("oversized")
                    archive_url = r.url
                with Image.open(BytesIO(data)) as image:
                    if image.width * image.height > 32000000 or image.format not in {"PNG","BMP","GIF","JPEG"}:continue
                    image.load()
                digest = sha256(data).hexdigest()
                if digest == NOT_FOUND: continue
                write_atomically(dest / "images" / digest, data)
                return wiki, {"digest":digest,"source":archive_url,"article":article}
            except (OSError, ValueError, Image.DecompressionBombError): continue
        return None
    with ThreadPoolExecutor(max_workers=5) as pool:
        for result in pool.map(recover, candidates.items()):
            if result:
                evidence[result[0]] = result[1]
                save_json(previous, evidence)
    print(len(evidence), "verified archival images", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    args = parser.parse_args()
    run(args.work, args.destination)
