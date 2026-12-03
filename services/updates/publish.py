"""Publish signed GAMS release announcements. Run on the release server (Python 3.6+)."""
import argparse
import base64
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.parse
import urllib.request

PRIVATE = Path('/var/lib/gams-updates')
PUBLIC = Path('/usr/share/nginx/html/gams/updates')
SOURCES = {'SDHLT': 'seedee/SDHLT', 'HLTools': 'speedrun-16/hltools'}


def version(text):
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._+-]{0,63}', text):
        raise ValueError('Invalid release version')
    return text


def encode(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(',', ':')).encode('utf-8')


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def atomic_write(path, data, mode):
    with tempfile.NamedTemporaryFile(dir=str(path.parent), delete=False) as out:
        try:
            out.write(data)
            out.flush()
            os.fsync(out.fileno())
            os.fchmod(out.fileno(), mode)
            os.replace(out.name, str(path))
        finally:
            if os.path.exists(out.name):
                os.unlink(out.name)


def publish_app(state, args):
    ver = version(args.version)
    source = Path(args.zip)
    if not 0 < source.stat().st_size <= 2147483648:
        raise ValueError('Invalid archive size')
    if not re.fullmatch('[a-f0-9]{64}', args.sha256) or digest(source) != args.sha256:
        raise ValueError('Uploaded ZIP checksum mismatch')
    record = dict(revision=args.revision, version=ver, sha256=args.sha256, bytes=source.stat().st_size)
    old = state.get('app', {})
    if args.revision < 1 or (args.revision <= old.get('revision', 0) and old != record):
        raise ValueError('Use a higher app revision')
    target = PUBLIC / ('GAMS-' + ver + '-win-x64.zip')
    if target.exists():
        if digest(target) != args.sha256:
            raise ValueError('A different ZIP already uses this version')
    else:
        with tempfile.NamedTemporaryFile(dir=str(PRIVATE), delete=False) as out:
            try:
                with source.open('rb') as stream:
                    shutil.copyfileobj(stream, out)
                out.flush()
                os.fsync(out.fileno())
                if digest(Path(out.name)) != args.sha256:
                    raise ValueError('Staged ZIP checksum mismatch')
                os.fchmod(out.fileno(), 0o644)
                os.link(out.name, str(target))
            finally:
                os.unlink(out.name)
    state['app'] = record


def windows_package(name, repo, tag, assets):
    filename = 'sdhlt-' + tag + '.zip' if name == 'SDHLT' else 'hltools-windows-x64.zip'
    url = 'https://github.com/' + repo + '/releases/download/' + tag + '/' + filename
    for asset in assets:
        digest = asset.get('digest') or ''
        size = asset.get('size', 0)
        if (asset.get('name') == filename and asset.get('browser_download_url') == url
                and asset.get('state') == 'uploaded' and 0 < size <= 64 * 1024 * 1024
                and re.fullmatch('sha256:[0-9a-f]{64}', digest)):
            return dict(url=url, bytes=size, sha256=digest[7:])
    return None


def refresh_compilers(state):
    entries = {row['name']: row for row in state['compilers']}
    failed = []
    for name, repo in sorted(SOURCES.items()):
        try:
            request = urllib.request.Request('https://api.github.com/repos/' + repo + '/releases/latest',
                                             headers={'User-Agent': 'GAMS-release-monitor'})
            with urllib.request.urlopen(request, timeout=20) as response:
                upstream = json.loads(response.read(256 * 1024 + 1).decode())
            tag = version(upstream['tag_name'])
            url = 'https://github.com/' + repo + '/releases/tag/' + tag
            if upstream['html_url'] != url or upstream['draft'] or upstream['prerelease']:
                raise ValueError('Unexpected upstream release')
            old = entries.get(name, {})
            package = windows_package(name, repo, tag, upstream.get('assets', []))
            if old.get('version') != tag or old.get('package') != package:
                entry = dict(name=name, version=tag, url=url, revision=old.get('revision', 0) + 1)
                if package:
                    entry['package'] = package
                entries[name] = entry
        except (ValueError, KeyError, OSError) as error:
            failed.append(name)
            print(name, str(error), file=sys.stderr)
    state['compilers'] = [entries[name] for name in sorted(entries)]
    return not failed


def announce_compiler(state, args):
    name, tag = version(args.name), version(args.version)
    link = urllib.parse.urlsplit(args.url)
    if name in SOURCES or name == 'GAMS' or link.scheme != 'https' or not link.hostname or link.username is not None:
        raise ValueError('Use an unmanaged compiler family and an official HTTPS release page')
    entries = {row['name']: row for row in state['compilers']}
    old = entries.get(name, {})
    if old.get('version') != tag or old.get('url') != args.url:
        entries[name] = dict(name=name, version=tag, url=args.url, revision=old.get('revision', 0) + 1)
    state['compilers'] = [entries[key] for key in sorted(entries)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action')
    publish = commands.add_parser('app')
    for field in ('version', 'sha256', 'zip'):
        publish.add_argument('--' + field, required=True)
    publish.add_argument('--revision', required=True, type=int)
    compiler = commands.add_parser('compiler')
    for field in ('name', 'version', 'url'):
        compiler.add_argument('--' + field, required=True)
    commands.add_parser('refresh-compilers')
    args = parser.parse_args()
    if not args.action:
        parser.error('Choose app, compiler or refresh-compilers')
    PUBLIC.mkdir(parents=True, exist_ok=True)
    with (PRIVATE / 'publisher.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        state_file = PRIVATE / 'state.json'
        state = json.loads(state_file.read_text()) if state_file.exists() else {'schema': 1, 'compilers': []}
        ok = True
        if args.action == 'app':
            publish_app(state, args)
        elif args.action == 'compiler':
            announce_compiler(state, args)
        else:
            ok = refresh_compilers(state)
        payload = encode(state)
        # Persist the intended release first. Re-running either command repairs an interrupted publication.
        atomic_write(state_file, payload, 0o600)
        if 'app' in state:
            signature = subprocess.run(['openssl', 'dgst', '-sha256', '-sign', str(PRIVATE / 'signing.pem')],
                                       input=payload, stdout=subprocess.PIPE, check=True).stdout
            envelope = encode({'payload': base64.b64encode(payload).decode(),
                               'signature': base64.b64encode(signature).decode()})
            manifest = PUBLIC / 'latest.json'
            if not manifest.exists() or manifest.read_bytes() != envelope:
                atomic_write(manifest, envelope, 0o644)
        print(payload.decode())
        return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
