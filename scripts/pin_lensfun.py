"""Pin the Lensfun lens database IPR offers to download: config/lensfun-database.json.

    python scripts/pin_lensfun.py [COMMIT]      (the current master of github.com/lensfun/lensfun by default)

The list holds each file of data/db at that commit, with its size and its SHA-256. IPR downloads the
files from that commit only and refuses any that differs. The data are under CC BY-SA 3.0; IPR holds
none of them, and keeps the credit beside the files it downloads.

After a change: run tests/make_lensfun_vectors.py and tests/check_lensfun_library.py on that commit, then
lensSourceTests --download FOLDER, which installs the database as IPR does.
"""
import hashlib
import json
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'config/lensfun-database.json'
API = 'https://api.github.com/repos/lensfun/lensfun'
FILES = 'https://raw.githubusercontent.com/lensfun/lensfun/{commit}/data/db/{name}'


def fetch(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'IPR'}), timeout=60) as reply:
        return reply.read()


def main():
    asked = sys.argv[1] if len(sys.argv) > 1 else 'master'
    commit = json.loads(fetch(f'{API}/commits/{asked}'))
    sha = commit['sha']
    files = []
    for entry in json.loads(fetch(f'{API}/contents/data/db?ref={sha}')):
        if entry['type'] == 'file' and entry['name'].endswith('.xml'):
            data = fetch(FILES.format(commit=sha, name=entry['name']))
            files.append({'name': entry['name'], 'bytes': len(data), 'sha256': hashlib.sha256(data).hexdigest()})
    files.sort(key=lambda f: f['name'])
    manifest = {
        'schema': 1, 'commit': sha, 'date': commit['commit']['committer']['date'][:10],
        'url': FILES.replace('{commit}', sha).replace('{name}', '%1'),
        'licence': 'Creative Commons Attribution-ShareAlike 3.0',
        'licence_url': 'https://creativecommons.org/licenses/by-sa/3.0/',
        'credit': 'Lensfun contributors, https://lensfun.github.io',
        'bytes': sum(f['bytes'] for f in files), 'files': files}
    MANIFEST.write_text(json.dumps(manifest, indent=1) + '\n', encoding='utf-8', newline='\n')
    print(sha, manifest['date'], len(files), 'files,', manifest['bytes'], 'bytes')


if __name__ == '__main__':
    main()
