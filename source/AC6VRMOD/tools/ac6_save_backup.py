"""Create and verify offline AC6 save generations. No restore or rotation."""
import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import stat
import subprocess
import sys


ROOT = Path(__file__).absolute().parents[1]
FILES = ('AC60000.ac6vr', 'AC60000.ac6vr.bak', 'AC60000.sl2', 'AC60000.sl2.bak')
MANIFEST = 'manifest.json'
GENERATION = re.compile(r'[0-9]{8}-[0-9]{6}-[0-9]{6}')


def _require(ok, reason):
    if not ok:
        raise ValueError(reason)


def _idle():
    """Fail closed on a failed process census as well as a running game."""
    _require(os.name == 'nt', 'backup requires Windows')
    shell = Path(os.environ['SystemRoot'])/'System32/WindowsPowerShell/v1.0/powershell.exe'
    probe = subprocess.run([shell, '-NoProfile', '-NonInteractive', '-Command',
        "$ErrorActionPreference='Stop';"
        "if(Get-Process | Where-Object ProcessName -in 'AC6VR','armoredcore6','me3','start_protected_game')"
        "{exit 1};exit 0"], creationflags=subprocess.CREATE_NO_WINDOW, timeout=10)
    _require(probe.returncode == 0, 'game, launcher or loader active, or process check failed')


def _plain(path, directory=False):
    info = path.lstat()
    _require(not (getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT),
             'reparse point in save or backup path')
    _require(stat.S_ISDIR(info.st_mode) if directory else stat.S_ISREG(info.st_mode),
             'unexpected file type')
    return info


def _directory(path):
    _require(path.is_absolute() and '..' not in path.parts, 'invalid directory')
    for part in reversed(path.parents):
        _plain(part, True)
    _plain(path, True)


def _config():
    return Path(os.environ['APPDATA'])/'ArmoredCore6/GraphicsConfig.xml'


def _profile(config):
    _require(config == _config(), 'unexpected graphics config path')
    _directory(config.parent)
    _plain(config)
    candidates = []
    for path in config.parent.iterdir():
        if path.name.isdecimal():
            _plain(path, True)
            candidates.append(path)
    _require(len(candidates) == 1 and candidates[0].name.isascii(), 'missing or ambiguous save profile')
    return candidates[0]


def _hashes(folder):
    result = {}
    for name in FILES:
        path = folder/name
        info = _plain(path)
        _require(info.st_size >= (1024 if name == FILES[0] else 1), 'empty or undersized '+name)
        with path.open('rb') as stream:
            digest = hashlib.file_digest(stream, 'sha256').hexdigest()
        result[name] = dict(size=info.st_size, sha256=digest)
    return result


def _unique(pairs):
    obj = dict(pairs)
    _require(len(obj) == len(pairs), 'duplicate manifest key')
    return obj


def _verify(folder, generation):
    _directory(folder)
    profile = folder.parent.name
    _require(GENERATION.fullmatch(generation) and profile.isascii() and profile.isdecimal(),
             'invalid generation or profile name')
    _require({p.name for p in folder.iterdir()} == {*FILES, MANIFEST}, 'incomplete or unexpected backup files')
    manifest = folder/MANIFEST
    _require(_plain(manifest).st_size <= 16384, 'oversized manifest')
    data = json.loads(manifest.read_text(encoding='utf-8'), object_pairs_hook=_unique)
    expected = dict(version=1, profile=profile, generation=generation, files=_hashes(folder))
    # JSON distinguishes true, numeric strings, integers and floats even when Python == does not.
    _require(json.dumps(data, sort_keys=True) == json.dumps(expected, sort_keys=True),
             'save backup verification failed')
    return expected


def verify_backup(generation: Path) -> dict:
    folder = generation.absolute()
    return _verify(folder, folder.name)


def _no_restore(parent):
    # Check the directory entry, not its target. A dangling link or other
    # reparse point must block backup just as a regular restore marker does.
    _directory(parent)
    _require(not any(p.name.casefold() == '.restore-in-progress' for p in parent.iterdir()),
             'save restore in progress or interrupted')


def _discard_stage(stage, identity, created):
    # Never recurse, change permissions or remove somebody else's pending files.
    try:
        _directory(stage)
        if not os.path.samestat(identity, stage.lstat()):
            return
        for path, original in created:
            if os.path.samestat(original, _plain(path)):
                path.unlink()
        stage.rmdir()
    except (OSError, ValueError):
        # A leftover .pending- directory cannot be selected as a generation.
        pass


def backup_before_launch(config: Path) -> Path:
    _idle()
    profile = _profile(config)
    _directory(ROOT.parent)
    parent = ROOT.parent/'AC6VR_SaveBackups'/profile.name
    for folder in (parent.parent, parent):
        folder.mkdir(exist_ok=True)
        _plain(folder, True)
    _no_restore(parent)
    before = _hashes(profile)

    def unchanged():
        _no_restore(parent)
        _require(_profile(config) == profile and _hashes(profile) == before,
                 'save profile or contents changed during backup')
        _idle()
        _no_restore(parent)

    latest = max((p for p in parent.iterdir() if GENERATION.fullmatch(p.name)), default=None)
    if latest is not None:
        try:
            existing = verify_backup(latest)
        except (OSError, ValueError):
            # Never replace a damaged or inaccessible archive, or change its ACL.
            existing = None
        if existing and existing['files'] == before:
            unchanged()
            return latest

    generation = datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    target = parent/generation
    # Ordinary mkdir inherits the profile directory's Windows ACL. Private
    # mode 0700 (including tempfile.mkdtemp) can exclude the other launch user.
    stage = parent/('.pending-'+secrets.token_hex(16))
    stage.mkdir()
    identity = _plain(stage, True)
    created = []
    try:
        _directory(stage)
        for name in FILES:
            _plain(profile/name)
            with (profile/name).open('rb') as src, (stage/name).open('xb') as dst:
                created.append((stage/name, os.fstat(dst.fileno())))
                shutil.copyfileobj(src, dst, 1024*1024)
                dst.flush()
                os.fsync(dst.fileno())
        with (stage/MANIFEST).open('x', encoding='utf-8') as stream:
            created.append((stage/MANIFEST, os.fstat(stream.fileno())))
            json.dump(dict(version=1, profile=profile.name, generation=generation, files=before),
                      stream, indent=2)
            stream.flush()
            os.fsync(stream.fileno())
        _verify(stage, generation)
        unchanged()
        # Same volume. Interrupted copies never acquire a generation name.
        stage.rename(target)
    except BaseException:
        _discard_stage(stage, identity, created)
        raise
    return target


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--backup', action='store_true')
    mode.add_argument('--verify', type=Path, metavar='GENERATION')
    args = parser.parse_args(argv)
    try:
        if args.backup:
            path = backup_before_launch(_config())
        else:
            path = args.verify.absolute()
            verify_backup(path)
        print(json.dumps(dict(result='verified', path=str(path))))
        return 0
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired) as exc:
        print(json.dumps(dict(result='stopped', reason=str(exc))), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
