"""Prepare static article translations outside the application. No network or model server."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sqlite3

from bs4 import BeautifulSoup, Comment, NavigableString
import ctranslate2
from markdown_it import MarkdownIt
import sentencepiece

from prepare_reading import write_atomically


# Keep engine identifiers, console commands, paths, units and quoted switches literal.
PROTECTED = re.compile(r"(https?://[^\s<>]+|[\w.:-]+[\\/][\w./\\:-]+\.\w+|"
                       r"\b[\w.-]+\.(?:bsp|map|rmf|jmf|fgd|wad|rad|lin|pts|prt|exe|dll|mdl|spr|tga|bmp|cfg|zip|png|jpg)\b|"
                       r"\b[a-zA-Z][a-zA-Z0-9]*_[a-zA-Z0-9_]+\b|(?<!\w)-[a-zA-Z]\w+|"
                       r"\b(?:GoldSrc|GoldSource|Hammer|Worldcraft|Half-Life|Sven Co-op|J\.A\.C\.K\.|"
                       r"HLCSG|HLBSP|HLVIS|HLRAD|BSP|CSG|VIS|RAD|WAD|FGD|FPS|SDK|NULL|HINT|SKIP|CLIP|ORIGIN|LEAK)\b)", re.I)
TERMS = {
    "brush": ("固体", "ブラシ", "브러시", "кисть"), "brushes": ("固体", "ブラシ", "브러시", "кисти"),
    "brush entity": ("固体实体", "ブラシエンティティ", "브러시 엔티티", "брашевая сущность"),
    "point entity": ("点实体", "ポイントエンティティ", "점 엔티티", "точечная сущность"),
    "pointfile": ("点文件", "ポイントファイル", "점 파일", "файл точек"),
    "texture": ("纹理", "テクスチャ", "텍스처", "текстура"),
    "textures": ("纹理", "テクスチャ", "텍스처", "текстуры"),
    "entity": ("实体", "エンティティ", "엔티티", "сущность"),
    "entities": ("实体", "エンティティ", "엔티티", "сущности"),
    "leak": ("漏点", "リーク", "누수", "утечка"), "leaks": ("漏点", "リーク", "누수", "утечки"),
}
LANGUAGES = ("zh-CN", "ja", "ko", "ru")
SPLIT = re.compile(r"(?<=[.!?])\s+(?=[A-Z])|\n+")
MARKDOWN = MarkdownIt("commonmark", {"html": False}).enable("table").enable("strikethrough")


def chunks(text):
    for segment in SPLIT.split(text.strip()):
        while len(segment) > 320:
            cut = segment.rfind(" ", 0, 320)
            if cut < 1:
                break
            yield segment[:cut]
            segment = segment[cut + 1:]
        if segment:
            yield segment


def adapt(text, lookup):
    parts = []
    for index, part in enumerate(PROTECTED.split(text)):
        if index % 2 or not re.search(r"[A-Za-z]{2}", part):
            parts.append(part)
            continue
        leading = part[:len(part) - len(part.lstrip())]
        trailing = part[len(part.rstrip()):]
        parts.append(leading + " ".join(lookup(x) for x in chunks(part)) + trailing)
    return "".join(parts)


def article(page, lookup):
    raw = page["body"]
    soup = BeautifulSoup(MARKDOWN.render(raw) if page["format"] == "markdown" else raw, "html.parser")
    for node in list(soup.find_all(string=True)):
        if isinstance(node, Comment) or node.find_parent(["code", "pre", "script", "style", "kbd", "samp"]):
            continue
        node.replace_with(NavigableString(adapt(str(node), lookup)))
    for image in soup.select("img[alt]"):
        image["alt"] = adapt(image["alt"], lookup)
    return str(soup)


def review(payload, pages):
    lang = payload["language"]
    for url, html in payload["articles"].items():
        soup = BeautifulSoup(html, "html.parser")
        for node in list(soup.find_all(string=True)):
            if "▁" in node and not node.find_parent(["code","pre","kbd","samp"]):
                node.replace_with(str(node).replace("▁"," "))
        for img in soup.select("img[alt]"):
            img["alt"] = img["alt"].replace("▁", " ")
        payload["articles"][url] = str(soup)
    if lang == "zh-CN":
        url = "https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks"
        source = BeautifulSoup(MARKDOWN.render(pages[url]["body"]), "html.parser")
        nodes = [n for n in source.find_all(string=True) if n.strip() and not n.find_parent(["code","pre"])]
        keys = list(dict.fromkeys(map(str,nodes)))
        reviewed = json.loads(Path(__file__).with_name("leak.zh-CN.json").read_bytes())
        if hashlib.sha256(json.dumps(keys,ensure_ascii=False).encode()).hexdigest() != reviewed["sourceNodesSha256"]:
            raise ValueError("The leak article changed; review its Chinese translation before publishing")
        replacements = dict(zip(keys,reviewed["nodes"],strict=True))
        for node in nodes:
            node.replace_with(replacements[str(node)])
        for img in source.select("img[alt]"):
            if img["alt"] == "User posted image": img["alt"] = "作者配图"
        payload["articles"][url] = str(source)
        payload["reviewed"] = [url]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("pack", "models", "work"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    parser.add_argument("--review-only", action="store_true")
    args = parser.parse_args()
    pages = json.loads((args.pack / "tutorial-pages.json").read_bytes())["pages"]
    if args.review_only:
        for lang in LANGUAGES:
            path = args.pack / "translations" / (lang + ".json")
            payload = json.loads(path.read_bytes())
            review(payload, pages)
            write_atomically(path,json.dumps(payload,ensure_ascii=False,separators=(",",":")).encode())
        return
    fragments = {}
    def collect(s):
        fragments[s] = None
        return s
    for page in pages.values():
        article(page, collect)
    db = sqlite3.connect(args.work / "translation-memory.sqlite")
    db.execute("create table if not exists memory (model text, source text, result text, primary key(model, source))")
    print(len(pages), "pages;", len(fragments), "unique prose segments", flush=True)
    for lang in LANGUAGES:
        model = next((args.models / lang.split("-")[0]).rglob("model.bin")).parent
        key = lang + "-" + hashlib.sha256((model / "model.bin").read_bytes()).hexdigest()
        table = dict(db.execute("select source,result from memory where model=?", (key,)))
        column = LANGUAGES.index(lang)
        table.update({s: TERMS[s.casefold()][column] for s in fragments if s.casefold() in TERMS})
        sp = sentencepiece.SentencePieceProcessor(model_file=str(model.parent / "sentencepiece.model"))
        translator = ctranslate2.Translator(str(model), device=args.device, intra_threads=5,
                                              compute_type="float16" if args.device == "cuda" else "int8")
        pending = sorted((s for s in fragments if s not in table), key=len)
        for start in range(0, len(pending), 192):
            group = pending[start:start + 192]
            tokens = [sp.encode(s, out_type=str) for s in group]
            output = translator.translate_batch(tokens, beam_size=2, max_batch_size=2048,
                         batch_type="tokens", max_input_length=0, max_decoding_length=384,
                         repetition_penalty=1.05)
            results = [sp.decode(x.hypotheses[0]).strip() or s for x, s in zip(output, group)]
            db.executemany("insert or replace into memory values(?,?,?)",
                           [(key,s,t) for s,t in zip(group,results)])
            db.commit()
            table.update(zip(group,results))
            if start % 1920 == 0:
                print(lang, start, "/", len(pending), flush=True)
        translator.unload_model()
        translated = {u:article(p,table.__getitem__) for u,p in pages.items()}
        payload = {"language":lang, "articles":translated,
                   "sources":{u:hashlib.sha256(p["body"].encode()).hexdigest() for u,p in pages.items()}}
        review(payload, pages)
        write_atomically(args.pack / "translations" / (lang+".json"),
                         json.dumps(payload,ensure_ascii=False,separators=(",",":")).encode())
        print(lang, len(translated), "translated articles", flush=True)


if __name__ == "__main__":
    main()
