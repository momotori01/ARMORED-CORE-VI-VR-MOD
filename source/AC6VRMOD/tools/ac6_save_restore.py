"""Check a known AC6 save generation. Only --apply writes to the profile.

python -I -B tools/ac6_save_restore.py --profile DIGITS --generation YYYYMMDD-HHMMSS-ffffff
Add --apply to restore the VR pair. Add --ordinary to select the ordinary pair instead.
The game must remain closed. The two replacements are atomic individually, not as a group.
"""
import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import sys
import tempfile

TOOLS = Path(__file__).absolute().parent
VR = 'AC60000.ac6vr'
ORDINARY = 'AC60000.sl2'


def require(test, message):
    if not test:
        raise ValueError(message)


def verify_backup(generation):
    sys.path.insert(0, str(TOOLS))
    try:
        from ac6_save_backup import verify_backup as verify
    finally:
        sys.path.pop(0)
    return verify(generation)


def locations():
    require(os.name == 'nt', 'Windows required')
    # Do not take a destination directory from the command line.
    name = ctypes.create_unicode_buffer(32768)
    require(ctypes.windll.shell32.SHGetFolderPathW(None, 26, None, 0, name) == 0,
            'Cannot locate roaming AppData')
    return TOOLS.parents[1] / 'AC6VR_SaveBackups', Path(name.value) / 'ArmoredCore6'


def idle():
    """Fail closed on unknown process state. No subprocess, UI, or focus change."""
    class Entry(ctypes.Structure):
        _fields_ = [('size', wintypes.DWORD), ('usage', wintypes.DWORD), ('pid', wintypes.DWORD),
                    ('heap', ctypes.c_size_t), ('module', wintypes.DWORD), ('threads', wintypes.DWORD),
                    ('parent', wintypes.DWORD), ('priority', wintypes.LONG), ('flags', wintypes.DWORD),
                    ('exe', wintypes.WCHAR * 260)]

    require(os.name == 'nt', 'Cannot check game state on this platform')
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    snapshot = kernel.CreateToolhelp32Snapshot
    snapshot.argtypes = [wintypes.DWORD, wintypes.DWORD]
    snapshot.restype = wintypes.HANDLE
    first, next_entry = kernel.Process32FirstW, kernel.Process32NextW
    for fn in (first, next_entry):
        fn.argtypes = [wintypes.HANDLE, ctypes.POINTER(Entry)]
        fn.restype = wintypes.BOOL
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    handle = snapshot(2, 0)
    require(handle and handle != wintypes.HANDLE(-1).value, 'Cannot list processes')
    try:
        e = Entry()
        e.size = ctypes.sizeof(e)
        require(first(handle, ctypes.byref(e)), 'Cannot read process list')
        while True:
            require(e.exe.casefold() not in {'armoredcore6.exe', 'ac6vr.exe', 'me3.exe',
                                            'start_protected_game.exe'}, 'Game or launcher is running')
            if not next_entry(handle, ctypes.byref(e)):
                require(ctypes.get_last_error() == 18, 'Incomplete process list')
                break
    finally:
        kernel.CloseHandle(handle)


def plain(st):
    return not stat.S_ISLNK(st.st_mode) and not (getattr(st, 'st_file_attributes', 0) &
                                                stat.FILE_ATTRIBUTE_REPARSE_POINT)


def directory(path):
    require(path.is_absolute() and '..' not in path.parts and not path.drive.startswith('\\\\'),
            'Invalid root')
    for p in (*reversed(path.parents), path):
        st = p.lstat()
        require(plain(st) and stat.S_ISDIR(st.st_mode), f'Unsafe directory: {p}')
    return path


def identity(path):
    try:
        st = path.lstat()
    except FileNotFoundError:
        return None
    require(plain(st) and stat.S_ISREG(st.st_mode) and st.st_nlink == 1, f'Unsafe file: {path}')
    return st.st_dev, st.st_ino


def describe(path):
    token = identity(path)
    if token is None:
        return None
    with path.open('rb') as f:
        st = os.fstat(f.fileno())
        require(token == (st.st_dev, st.st_ino), 'File exchanged before read')
        digest = hashlib.file_digest(f, 'sha256').hexdigest()
    require(identity(path) == token, 'File exchanged during read')
    return dict(size=st.st_size, sha256=digest)


def copy_checked(src, dst, expected):
    directory(src.parent)
    directory(dst.parent)
    require(identity(src) is not None, 'Missing source')
    with src.open('rb') as r, dst.open('xb') as w:
        shutil.copyfileobj(r, w)
        w.flush()
        os.fsync(w.fileno())
    require(describe(dst) == expected, f'Copy verification failed: {dst}')


def restore(profile, generation, *, ordinary=False, apply=False):
    require(re.fullmatch('[0-9]+', profile), 'Invalid profile')
    require(re.fullmatch('[0-9]{8}-[0-9]{6}-[0-9]{6}', generation), 'Invalid generation')
    datetime.strptime(generation, '%Y%m%d-%H%M%S-%f')
    idle()
    backups, saves = locations()
    base = directory(backups / profile)
    source = directory(base / generation)
    target = directory(saves / profile)
    names = [ORDINARY if ordinary else VR]
    names.insert(0, names[0] + '.bak')  # Install the companion first.
    all_names = {n+s for n in (VR, ORDINARY) for s in ('', '.bak')}
    for filename in (*all_names, 'manifest.json'):
        require(identity(source / filename) is not None, f'Missing backup file: {filename}')
    manifest = verify_backup(source)
    require(manifest['version'] == 1 and manifest['profile'] == profile and
            manifest['generation'] == generation and set(manifest['files']) == all_names,
            'Backup identity mismatch')
    wanted = {n: manifest['files'][n] for n in names}
    for n in names:
        require(wanted[n]['size'] > 0 and describe(source / n) == wanted[n], f'Bad backup: {n}')
    current = {n: describe(target / n) for n in names}
    report = dict(profile=profile, generation=generation, pair=names,
                  differs=[n for n in names if current[n] != wanted[n]], applied=False)
    if not apply or not report['differs']:
        return report

    # Serialize competing restore commands, including attempts on the other pair.
    lock = base / '.restore-in-progress'
    with lock.open('x', encoding='utf-8') as f:
        json.dump(dict(profile=profile, generation=generation, pair=names), f)
    incomplete = False
    work = None
    undo = None
    try:
        idle()
        history = base / 'restores'
        history.mkdir(exist_ok=True)
        directory(history)
        undo = directory(Path(tempfile.mkdtemp(prefix=datetime.now().strftime('%Y%m%d-%H%M%S-'),
                                               dir=history)))
        for n in names:
            if current[n] is not None:
                copy_checked(target / n, undo / n, current[n])
        with (undo / 'before.json').open('x', encoding='utf-8') as f:
            json.dump(dict(profile=profile, generation=generation, files=current), f)
            f.flush()
            os.fsync(f.fileno())
        report['preserved'] = str(undo)
        work = directory(Path(tempfile.mkdtemp(prefix='.ac6-restore-', dir=target)))
        replacement = {}
        for n in names:
            copy_checked(source / n, work / n, wanted[n])
            replacement[n] = identity(work / n)
            if current[n] is not None:
                copy_checked(undo / n, work / ('old-' + n), current[n])
        attempted = []
        try:
            for n in names:
                idle()
                directory(work)
                require(describe(target / n) == current[n], 'Save changed during staging')
                require(identity(work / n) == replacement[n] and describe(work / n) == wanted[n],
                        'Staged file changed')
                attempted.append(n)
                incomplete = True
                os.replace(work / n, target / n)
            require(all(describe(target / n) == wanted[n] for n in names), 'Restored pair mismatch')
            incomplete = False
        except BaseException as cause:
            failures = []
            for n in reversed(attempted):
                try:
                    directory(work)
                    if identity(target / n) == replacement[n]:
                        if current[n] is None:
                            (target / n).unlink()
                        else:
                            old = work / ('old-' + n)
                            require(describe(old) == current[n], 'Rollback source changed')
                            os.replace(old, target / n)
                    require(describe(target / n) == current[n], 'Original not restored')
                except Exception:
                    failures.append(n)
            if failures:
                raise RuntimeError(f'Rollback incomplete for {failures}. Preserved originals: {undo}. '
                                   f'Launch blocked by {lock}') from cause
            incomplete = False
            raise
        report['applied'] = True
        return report
    finally:
        try:
            if work is not None:
                directory(work)
                for n in names:
                    for leaf in (n, 'old-' + n):
                        if identity(work / leaf) is not None:
                            (work / leaf).unlink()
                work.rmdir()
        finally:
            # Also block automatic launch after an interrupted rollback.
            if not incomplete:
                lock.unlink()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument('--profile', required=True)
    parser.add_argument('--generation', required=True)
    parser.add_argument('--apply', action='store_true', help='replace the selected pair after verification')
    parser.add_argument('--ordinary', action='store_true', help='select ordinary .sl2 pair instead of VR')
    args = parser.parse_args(argv)
    try:
        require(sys.flags.isolated and sys.flags.dont_write_bytecode, 'Run with python -I -B')
        print(json.dumps(restore(**vars(args)), ensure_ascii=False))
        return 0
    except Exception as exc:
        print(f'Restore refused or failed: {exc}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
