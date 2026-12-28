"""Synthetic saves in temporary directories only. Never access a desktop profile."""
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
import os
from pathlib import Path
import stat
import sys
import tempfile
import unittest
from unittest.mock import patch, Mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import ac6_save_backup as backup


class BackupTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        top = Path(tmp.name)
        self.config = top/'ArmoredCore6/GraphicsConfig.xml'
        self.source = self.config.parent/'76540000000000001'
        self.parent = top/'AC6VR_SaveBackups'/self.source.name
        self.source.mkdir(parents=True)
        self.config.write_bytes(b'config')
        self.files = {name:bytes([i])*2048 for i,name in enumerate(backup.FILES)}
        for name,data in self.files.items():
            (self.source/name).write_bytes(data)
        for context in (patch.dict(os.environ, APPDATA=str(top)), patch.object(backup,'ROOT',top/'AC6VRMOD')):
            context.start()
            self.addCleanup(context.stop)
        idle = patch.object(backup,'_idle')
        self.idle = idle.start()
        self.addCleanup(idle.stop)

    def save(self):
        return backup.backup_before_launch(self.config)

    def test_backup_manifest_reuse_changed_profile_data(self):
        first = self.save()
        self.assertEqual(first.parent,self.parent)
        self.assertRegex(first.name,r'^\d{8}-\d{6}-\d{6}$')
        expected = dict(version=1, profile=self.source.name, generation=first.name, files={
            n:dict(size=len(data),sha256=hashlib.sha256(data).hexdigest()) for n,data in self.files.items()})
        self.assertEqual(backup.verify_backup(first),expected)
        self.assertEqual(self.save(),first)
        (self.source/backup.FILES[3]).write_bytes(b'z'*2048)
        second = self.save()
        self.assertNotEqual(second,first)
        self.assertEqual(backup.verify_backup(first),expected)
        self.assertEqual((second/backup.FILES[3]).read_bytes(),b'z'*2048)
        self.assertEqual(self.config.read_bytes(),b'config')

    def test_busy_before_or_during_copy(self):
        self.idle.side_effect = [ValueError('busy'),None,ValueError('started')]
        with self.assertRaises(ValueError):
            self.save()
        self.assertFalse(self.parent.exists())
        with self.assertRaises(ValueError):
            self.save()
        self.assertEqual(list(self.parent.iterdir()),[])

    def test_corrupt_backup_not_reused(self):
        first = self.save()
        (first/backup.FILES[1]).write_bytes(b'X'*2048)
        with self.assertRaises(ValueError):
            backup.verify_backup(first)
        self.assertNotEqual(first,self.save())
        self.assertTrue(first.exists())

    def test_restore_marker_blocks_before_read_even_if_target_missing(self):
        self.parent.mkdir(parents=True)
        marker = self.parent/'.restore-in-progress'
        marker.write_bytes(b'interrupted')
        with patch.object(backup,'_hashes') as read, self.assertRaisesRegex(ValueError,'restore'):
            self.save()
        read.assert_not_called()
        self.assertEqual(marker.read_bytes(),b'interrupted')
        marker.unlink()
        # Simulate an unresolvable reparse point (entry listed, target absent).
        original = Path.iterdir
        def entries(path):
            if path == self.parent:
                return iter([marker])
            return original(path)
        with patch.object(Path,'iterdir',entries), self.assertRaisesRegex(ValueError,'restore'):
            self.save()

    def test_restore_begins_before_publish_or_reuse(self):
        marker = self.parent/'.restore-in-progress'
        verified = self.save()
        def start_on_final_check():
            if self.idle.call_count == 2:
                marker.mkdir()
        self.idle.side_effect = start_on_final_check
        for change in (False,True):
            self.idle.reset_mock()
            if change:
                (self.source/backup.FILES[1]).write_bytes(b'y'*2048)
            with self.assertRaisesRegex(ValueError,'restore'):
                self.save()
            self.assertEqual(set(self.parent.iterdir()),{marker,verified})
            marker.rmdir()

    def test_missing_undersized_or_ambiguous(self):
        with self.assertRaises(ValueError):
            backup.backup_before_launch(self.config.with_name('other.xml'))
        other = self.config.parent/'222'
        other.mkdir()
        with self.assertRaises(ValueError):
            self.save()
        other.rmdir()
        (self.source/backup.FILES[0]).write_bytes(b'z'*1023)
        with self.assertRaises(ValueError):
            self.save()
        (self.source/backup.FILES[0]).write_bytes(b'z'*1024)
        (self.source/backup.FILES[2]).unlink()
        with self.assertRaises(FileNotFoundError):
            self.save()
        self.assertEqual(list(self.parent.iterdir()),[])

    def test_partial_failure(self):
        with patch.object(backup.shutil,'copyfileobj',side_effect=OSError('disk full')):
            with self.assertRaises(OSError):
                self.save()
        self.assertEqual(list(self.parent.iterdir()),[])

    def test_pending_inherits_normal_mkdir_and_is_exclusive(self):
        calls = []
        mkdir = Path.mkdir
        def capture(path, mode=0o777, parents=False, exist_ok=False):
            if path.name.startswith('.pending-'):
                calls.append((path.parent,mode,parents,exist_ok))
            return mkdir(path,mode,parents,exist_ok)
        with patch.object(Path,'mkdir',capture):
            first = self.save()
        self.assertEqual(calls,[(self.parent,0o777,False,False)])
        other = self.parent/'.pending-collision'
        other.mkdir()
        marker = other/'manifest.json'
        marker.write_bytes(b'other backup')
        (self.source/backup.FILES[2]).write_bytes(b'x'*2048)
        with patch.object(backup.secrets,'token_hex',return_value='collision'), self.assertRaises(FileExistsError):
            self.save()
        self.assertEqual(marker.read_bytes(),b'other backup')
        self.assertEqual(set(self.parent.iterdir()),{other,first})

    def test_failed_publish_cleans_only_owned_files(self):
        def interrupt(src,dst,n):
            (Path(dst.name).parent/'other').write_bytes(b'untouched')
            raise OSError('disk full')
        with patch.object(backup.shutil,'copyfileobj',side_effect=interrupt), self.assertRaises(OSError):
            self.save()
        stage, = self.parent.iterdir()
        self.assertTrue(stage.name.startswith('.pending-'))
        self.assertEqual(list(stage.iterdir()),[stage/'other'])
        self.assertEqual((stage/'other').read_bytes(),b'untouched')

    def test_inaccessible_previous_generation_left_intact(self):
        first = self.save()
        with patch.object(backup,'verify_backup',side_effect=PermissionError):
            second = self.save()
        self.assertNotEqual(first,second)
        self.assertEqual(backup.verify_backup(first)['files'],backup.verify_backup(second)['files'])

    def test_source_change_after_copy(self):
        verify = backup._verify
        def modify(folder,generation):
            result = verify(folder,generation)
            (self.source/backup.FILES[0]).write_bytes(b'Z'*2048)
            return result
        with patch.object(backup,'_verify',side_effect=modify):
            with self.assertRaisesRegex(ValueError,'changed'):
                self.save()
        self.assertEqual(list(self.parent.iterdir()),[])

    def test_copy_corrupted_before_publishing(self):
        with patch.object(backup.shutil,'copyfileobj',side_effect=lambda src,dst,n:dst.write(b'X'*2048)):
            with self.assertRaises(ValueError):
                self.save()
        self.assertEqual(list(self.parent.iterdir()),[])

    def test_reparse_rejection(self):
        original = Path.lstat
        for target in (self.source, self.source/backup.FILES[2], self.parent.parent, self.parent):
            def fake(path):
                if path == target:
                    return Mock(st_file_attributes=stat.FILE_ATTRIBUTE_REPARSE_POINT)
                return original(path)
            with patch.object(Path,'lstat',fake),self.assertRaisesRegex(ValueError,'reparse'):
                self.save()

    def test_cli_and_manifest(self):
        buf = io.StringIO()
        with redirect_stdout(buf):
            self.assertEqual(backup.main(['--backup']),0)
        folder = Path(json.loads(buf.getvalue())['path'])
        with redirect_stdout(io.StringIO()):
            self.assertEqual(backup.main(['--verify',str(folder)]),0)
        manifest = folder/'manifest.json'
        doc = json.loads(manifest.read_text(encoding='utf-8'))
        for change in ({'version':True},{'generation':'other'},{'profile':'999'}):
            manifest.write_text(json.dumps({**doc,**change}),encoding='utf-8')
            with redirect_stderr(io.StringIO()):
                self.assertEqual(backup.main(['--verify',str(folder)]),1)


if __name__ == '__main__':
    unittest.main()
