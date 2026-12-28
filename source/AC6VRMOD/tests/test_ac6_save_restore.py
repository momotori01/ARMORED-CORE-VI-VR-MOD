"""Synthetic profiles only. Exercise the real verifier, never the user's saves."""
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).absolute().parents[1] / 'tools'))
import ac6_save_restore as r

P = '1000555'
G = '20261222-030405-123456'
VR = (r.VR, r.VR + '.bak')
ORD = (r.ORDINARY, r.ORDINARY + '.bak')


class RestoreTests(unittest.TestCase):
    def setUp(self):
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.root = Path(td.name)
        self.backups = self.root/'archive'
        self.saves = self.root/'live'
        self.src = self.backups/P/G
        self.dst = self.saves/P
        self.src.mkdir(parents=True)
        self.dst.mkdir(parents=True)
        for mocker in (patch.object(r, 'locations', return_value=(self.backups, self.saves)),
                       patch.object(r, 'idle')):
            mocker.start()
            self.addCleanup(mocker.stop)
        self.before = {}
        self.wanted = {}
        files = {}
        for i, name in enumerate(VR + ORD):
            data = bytes([i+1])*2048
            self.wanted[name] = data
            files[name] = dict(size=len(data), sha256=hashlib.sha256(data).hexdigest())
            (self.src/name).write_bytes(data)
            self.before[name] = b'damaged' + bytes([i])
            (self.dst/name).write_bytes(self.before[name])
        self.manifest = self.src/'manifest.json'
        self.manifest.write_text(json.dumps(dict(version=1, profile=P, generation=G, files=files)),
                                 encoding='utf-8')
        self.argv = ['--profile', P, '--generation', G]

    def execute(self, **kwargs):
        return r.restore(P, G, apply=True, **kwargs)

    def check(self, expected):
        self.assertEqual({p.name:p.read_bytes() for p in self.dst.iterdir()}, expected)
        self.assertFalse((self.backups/P/'.restore-in-progress').exists())

    def test_default_is_read_only(self):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(r.main(self.argv), 0)
        self.assertFalse(json.loads(out.getvalue())['applied'])
        self.assertEqual(set((self.backups/P).iterdir()), {self.src})
        self.check(self.before)

    def test_explicit_only(self):
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            r.main(self.argv + ['--app'])
        self.check(self.before)

    def test_apply_vr_and_preserve(self):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(r.main(self.argv+['--apply']), 0)
        report = json.loads(out.getvalue())
        self.assertTrue(report['applied'])
        undo = Path(report['preserved'])
        self.check(self.before | {n:self.wanted[n] for n in VR})
        for n in VR:
            self.assertEqual((undo/n).read_bytes(), self.before[n])
        self.assertEqual(set(p.name for p in undo.iterdir()), {*VR, 'before.json'})
        self.assertFalse(self.execute()['applied'])
        self.assertEqual(len(list(undo.parent.iterdir())), 1)

    def test_ordinary_requires_apply(self):
        self.assertFalse(r.restore(P, G, ordinary=True)['applied'])
        self.check(self.before)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(r.main(self.argv+['--apply','--ordinary']), 0)
        self.check(self.before | {n:self.wanted[n] for n in ORD})

    def test_missing_and_empty(self):
        (self.dst/VR[0]).unlink()
        (self.dst/VR[1]).write_bytes(b'')
        undo = Path(self.execute()['preserved'])
        self.check(self.before | {n:self.wanted[n] for n in VR})
        self.assertIsNone(json.loads((undo/'before.json').read_text())['files'][VR[0]])
        self.assertEqual((undo/VR[1]).read_bytes(), b'')

    def test_ordinary_corruption_rejects_incomplete_generation(self):
        (self.src/ORD[0]).write_bytes(b'changed')
        with self.assertRaises(ValueError):
            self.execute()
        self.check(self.before)

    def test_mismatched_profile(self):
        self.manifest.write_text(self.manifest.read_text().replace(P,'9000111'))
        with self.assertRaises(ValueError):
            self.execute()
        self.check(self.before)

    def test_paths(self):
        for p,g in [('..',G),(P+'/a',G),('１',G),(P,'../'+G),(P,G+':x'),(P,G+' '),
                    (P,'20260231-000000-000000')]:
            with self.subTest(p=p,g=g), self.assertRaises(ValueError):
                r.restore(p,g,apply=True)
        self.check(self.before)

    def test_hardlink_refused(self):
        os.link(self.dst/VR[0], self.root/'second')
        with self.assertRaises(ValueError):
            self.execute()
        self.check(self.before)

    def test_reparse_point_refused(self):
        original = Path.lstat
        class Unsafe:
            st_file_attributes = r.stat.FILE_ATTRIBUTE_REPARSE_POINT
            st_mode = r.stat.S_IFDIR
        with patch.object(Path, 'lstat', lambda p: Unsafe() if p == self.saves else original(p)):
            with self.assertRaises(ValueError):
                self.execute()
        self.check(self.before)

    def test_running(self):
        r.idle.side_effect = ValueError('busy')
        with self.assertRaises(ValueError):
            self.execute()
        self.check(self.before)

    def test_game_starts_during_staging(self):
        r.idle.side_effect = [None,None,ValueError('busy')]
        with self.assertRaises(ValueError):
            self.execute()
        self.check(self.before)

    def test_lock_held(self):
        lock = self.backups/P/'.restore-in-progress'
        lock.write_bytes(b'busy')
        with self.assertRaises(FileExistsError):
            self.execute()
        self.assertEqual(lock.read_bytes(), b'busy')
        lock.unlink()
        self.check(self.before)

    def test_second_replace_failure_rollback(self):
        replace = os.replace
        def fail(src,dst):
            if src.name==VR[0]:
                raise OSError('simulated second write failure')
            replace(src,dst)
        with patch.object(os,'replace',fail), self.assertRaises(OSError):
            self.execute()
        self.check(self.before)

    def test_rollback_to_missing(self):
        (self.dst/VR[1]).unlink()
        self.before.pop(VR[1])
        replace = os.replace
        def fail(src,dst):
            replace(src,dst)
            if src.name==VR[0]:
                raise OSError('error after swap')
        with patch.object(os,'replace',fail), self.assertRaises(OSError):
            self.execute()
        self.check(self.before)

    def test_validation_failure_rollback(self):
        replace = os.replace
        def corrupt(src,dst):
            replace(src,dst)
            if src.name==VR[0]:
                dst.write_bytes(b'corrupt')
        with patch.object(os,'replace',corrupt), self.assertRaisesRegex(ValueError, 'pair mismatch'):
            self.execute()
        self.check(self.before)

    def test_rollback_failure_preserves_both(self):
        replace = os.replace
        def fail(src,dst):
            if src.name!=VR[1]:
                raise OSError('busy')
            replace(src,dst)
        with patch.object(os,'replace',fail), self.assertRaisesRegex(RuntimeError,'Rollback incomplete'):
            self.execute()
        self.assertTrue((self.backups/P/'.restore-in-progress').is_file())
        undo, = (self.backups/P/'restores').iterdir()
        for name in VR:
            self.assertEqual((undo/name).read_bytes(), self.before[name])


if __name__ == '__main__':
    unittest.main()
