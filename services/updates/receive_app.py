from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

private = Path('/var/lib/gams-updates')
command = os.environ.get('SSH_ORIGINAL_COMMAND', '')
if command == 'gams-release-check':
    print('GAMS software release access ready')
    sys.exit(0)
match = re.fullmatch(r'gams-release ([0-9][A-Za-z0-9._+-]{0,63}) ([1-9][0-9]{0,8}) ([0-9a-f]{64}) ([1-9][0-9]{0,9})', command)
if not match:
    sys.exit('Expected gams-release VERSION REVISION SHA256 BYTES')
version, revision, sha, size = match.groups()
remaining = int(size)
if remaining > 2147483648:
    sys.exit('Release exceeds feed size limit')
with tempfile.NamedTemporaryFile(dir=str(private), prefix='incoming-app-') as archive:
    while remaining:
        block = sys.stdin.buffer.read(min(1024*1024, remaining))
        if not block:
            sys.exit('Incomplete archive')
        archive.write(block)
        remaining -= len(block)
    if sys.stdin.buffer.read(1):
        sys.exit('Unexpected trailing data')
    archive.flush()
    subprocess.run(['/usr/bin/python3', str(private/'publish.py'), 'app', '--version', version,
                    '--revision', revision, '--sha256', sha, '--zip', archive.name], check=True)
    restore = Path('/sbin/restorecon')
    if restore.is_file():
        public = Path('/usr/share/nginx/html/gams/updates')
        subprocess.run([str(restore), str(public/('GAMS-'+version+'-win-x64.zip')), str(public/'latest.json')], check=True)
