"""Check the staged ports tree without compiling or opening a game image."""
import argparse
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def git(*args):
    return subprocess.check_output(['git', '-C', ROOT, *args])


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def check_profile(files, target, version):
    folder = f'ports/{target}/profile/'
    layout = files[folder + 'layout.inc']
    sigs = files[folder + 'signatures.inc']
    sha = version['exe_sha1']
    require(re.fullmatch('[0-9a-f]{40}', sha), f'{target}: invalid game fingerprint')
    known = re.findall(r'^DD_KNOWN_BUILD\("([^"]+)"', sigs, re.M)
    br = target == 'black-reliquary'
    require(known == ([] if br else [sha]), f'{target}: wrong known-build policy')
    rows = re.findall(r'^DD_LAYOUT\((\w+),[^,]+,[^,]+,[^,]+,\s*(\w+),', layout, re.M)
    active = {name for name, status in rows if status == 'RUNTIME'}
    disabled = {name for name, status in rows if status == 'NONE'}
    evidence = re.findall(r'^DD_EVIDENCE\((\w+),', layout, re.M)
    unverified = re.findall(r'^DD_UNVERIFIED\((\w+),', layout, re.M)
    require(len(dict(rows)) == len(rows) and active <= set(evidence), f'{target}: duplicate or unwitnessed layout')
    require(disabled == set(unverified) and len(unverified) == len(disabled), f'{target}: missing or duplicate exclusions')
    if br:
        require(active == set(evidence) and len(active) == 14 and len(disabled) == 286,
                'BR: do not enable unchecked DD1 layouts')
    else:
        offline = set(re.findall(r'^DD_OFFLINE\((\w+),', layout, re.M))
        require(not disabled and all(s == 'RUNTIME' or (s == 'OFFLINE' and n in offline) for n, s in rows),
                'DD1: missing offline check')
    counts = len(rows), len(evidence), len(re.findall(r'^DD_SIG\(', sigs, re.M))
    require(counts == ((300, 23, 65) if br else (297, 117, 65)), f'{target}: review the changed profile counts')
    print(f'{target}: {counts[0]} layouts, {counts[1]} witnesses, {counts[2]} signatures')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', required=True, help='base of the ports-only change, e.g. origin/main')
    args = parser.parse_args()
    base = git('rev-parse', '--verify', '--end-of-options', args.base + '^{commit}').decode().strip()
    changed = git('diff', '--cached', '--no-renames', '--name-only', '-z', base, '--').split(b'\0')
    require(all(p.startswith(b'ports/') for p in changed if p), 'Change outside ports/; separate the upstream update.')
    files = {}
    entries = git('ls-files', '--stage', '-z', '--', 'ports/').split(b'\0')
    for item in filter(None, entries):
        meta, path = item.decode('utf-8').split('\t', 1)
        mode, oid, stage = meta.split()
        require(mode == '100644' and stage == '0', f'Unexpected mode or unresolved path: {path}')
        require(Path(path).suffix in {'.h', '.hpp', '.cpp', '.c', '.inc', '.def', '.md', '.py', '.json'},
                f'Not a port source: {path}')
        text = git('cat-file', 'blob', oid).decode('utf-8')
        require('\0' not in text, f'Binary data: {path}')
        files[path] = text
    versions = json.loads(files['ports/versions.json'])
    for target in ('win32', 'black-reliquary'):
        check_profile(files, target, versions[target])
    print(f'OK: {len(files)} indexed source files; no changes outside ports/.')


if __name__ == '__main__':
    main()
