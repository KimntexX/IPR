"""Builds the LibRaw validated on Windows for the Linux builds (#96).

Ubuntu 24.04 ships LibRaw 0.21.2, which reads wrong black levels on the R6 Mark III CR3. The
Windows packages use 0.22.3 from vcpkg; this script builds the same release from its pinned
archive, with the same options (lcms and zlib, no OpenMP, no JPEG codec; jasper, for RED files
only, is not in Ubuntu 24.04). The Flatpak builds the same archive (packaging/flatpak).
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request

VERSION = '0.22.3'
URL = 'https://www.libraw.org/data/LibRaw-0.22.3.tar.gz'
SHA256 = '789f3c33466210a1a0907f747a97c715d21bbf4af712f257fcbbd90111b227e4'
CONFIGURE = ['--disable-static', '--disable-examples', '--disable-openmp', '--disable-jpeg',
             '--disable-jasper', '--enable-lcms', '--enable-zlib']
STAMP = 'ipr-libraw-version.txt'


def digest(path):
    hasher = hashlib.sha256()
    with open(path, 'rb') as stream:
        for block in iter(lambda: stream.read(1 << 20), b''):
            hasher.update(block)
    return hasher.hexdigest()


def installed(prefix):
    """The prefix already holds this build: its stamp, headers and library."""
    prefix = Path(prefix)
    stamp = prefix / STAMP
    return (stamp.is_file() and stamp.read_text(encoding='utf8').strip() == VERSION + ' ' + ' '.join(CONFIGURE)
            and (prefix / 'include/libraw/libraw.h').is_file() and (prefix / 'lib/libraw.so').exists())


def extract(archive, destination):
    """The archive's single top folder; the data filter refuses links and paths outside it."""
    destination = Path(destination)
    destination.mkdir(parents=True)
    with tarfile.open(archive) as stream:
        stream.extractall(destination, filter='data')
    folders = [path for path in destination.iterdir() if path.is_dir()]
    if len(folders) != 1:
        raise ValueError('The archive does not hold one top folder')
    return folders[0]


def build(prefix, download=urllib.request.urlretrieve, run=subprocess.run):
    prefix = Path(prefix).resolve()
    if installed(prefix):
        print(f'LibRaw {VERSION} already in {prefix}', flush=True)
        return prefix
    with tempfile.TemporaryDirectory(prefix='ipr-libraw-') as temporary:
        work = Path(temporary)
        archive = work / 'LibRaw.tar.gz'
        download(URL, archive)
        if digest(archive) != SHA256:
            raise ValueError('The LibRaw archive does not match its pinned SHA-256')
        source = extract(archive, work / 'source')
        if prefix.exists():
            shutil.rmtree(prefix)
        jobs = str(os.cpu_count() or 2)
        run(['./configure', '--prefix=' + str(prefix)] + CONFIGURE, cwd=source, check=True)
        run(['make', '-j', jobs], cwd=source, check=True)
        run(['make', 'install'], cwd=source, check=True)
    (prefix / STAMP).write_text(VERSION + ' ' + ' '.join(CONFIGURE) + '\n', encoding='utf8')
    return prefix


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--prefix', type=Path, required=True)
    args = parser.parse_args()
    print(build(args.prefix), flush=True)


if __name__ == '__main__':
    main()
