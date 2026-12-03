"""Run on a Linux release host with python3 update_publish.py [path/to/publish.py]."""
import importlib.util
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import patch

source = Path(sys.argv.pop()) if len(sys.argv) == 2 else Path(__file__).resolve().parents[2] / 'services/updates/publish.py'
spec = importlib.util.spec_from_file_location('publisher', str(source))
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)


class PublisherTest(unittest.TestCase):
    def test_only_official_windows_asset_with_digest_is_installable(self):
        repo, tag = 'speedrun-16/hltools', 'v2'
        filename = 'hltools-windows-x64.zip'
        url = 'https://github.com/' + repo + '/releases/download/' + tag + '/' + filename
        good = dict(name=filename, browser_download_url=url, state='uploaded', size=123, digest='sha256:' + 'a' * 64)
        for bad in [dict(good, name='linux.tar.gz'), dict(good, digest=None),
                    dict(good, browser_download_url='https://example.org/file.zip'), dict(good, size=0)]:
            self.assertIsNone(publisher.windows_package('HLTools', repo, tag, [bad]))
        self.assertEqual(publisher.windows_package('HLTools', repo, tag, [good]),
                         dict(url=url, bytes=123, sha256='a' * 64))

    def test_archive_retry_and_existing_version_protection(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            private, public = root / 'private', root / 'public'
            private.mkdir()
            public.mkdir()
            archive = private / 'example.zip'
            archive.write_bytes(b'synthetic archive')
            args = SimpleNamespace(zip=str(archive), version='1.0', revision=2, sha256=publisher.digest(archive))
            state = {}
            with patch.object(publisher, 'PRIVATE', private), patch.object(publisher, 'PUBLIC', public):
                publisher.publish_app(state, args)
                publisher.publish_app(state, args)
                archive.write_bytes(b'changed')
                with self.assertRaises(ValueError):
                    publisher.publish_app(state, args)
                args.sha256 = publisher.digest(archive)
                args.revision += 1
                with self.assertRaises(ValueError):
                    publisher.publish_app(state, args)
                self.assertEqual((public / 'GAMS-1.0-win-x64.zip').read_bytes(), b'synthetic archive')
                self.assertEqual(state['app']['revision'], 2)

    def test_manual_announcements_are_idempotent(self):
        state = {'compilers': []}
        args = SimpleNamespace(name='Example', version='v1', url='https://example.org/releases/v1')
        publisher.announce_compiler(state, args)
        publisher.announce_compiler(state, args)
        self.assertEqual(state['compilers'][0]['revision'], 1)
        args.version = 'v2'
        publisher.announce_compiler(state, args)
        self.assertEqual(state['compilers'][0]['revision'], 2)
        args.url = 'file:///tmp/invalid'
        with self.assertRaises(ValueError):
            publisher.announce_compiler(state, args)

    def test_partial_upstream_outage_keeps_prior_records(self):
        old = dict(name='SDHLT', version='v1', revision=5, url='https://example.org/v1')
        state = {'compilers': [old]}
        def release(request, timeout):
            if 'SDHLT' in request.full_url:
                raise OSError('synthetic offline upstream')
            return io.BytesIO(json.dumps(dict(tag_name='v2', draft=False, prerelease=False,
                html_url='https://github.com/speedrun-16/hltools/releases/tag/v2')).encode())
        with patch.object(publisher.urllib.request, 'urlopen', release):
            self.assertFalse(publisher.refresh_compilers(state))
            self.assertFalse(publisher.refresh_compilers(state))
        self.assertIn(old, state['compilers'])
        self.assertEqual(state['compilers'][0]['revision'], 1)


if __name__ == '__main__':
    unittest.main()
