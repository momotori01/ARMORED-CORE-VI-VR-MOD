"""Launch option checks with no installed game, display or environment changes."""
from pathlib import Path
import sys
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import auto_ac_test as route


class Options(unittest.TestCase):
    def check(self, *, trainer=False, **options):
        env = {'AC6VR_'+k: str(v) for k, v in options.items()}
        before = env.copy()
        try:
            route.validate_diagnostics(env, trainer=trainer)
        finally:
            self.assertEqual(env, before)

    def reject(self, key, **options):
        with self.subTest(options=options), self.assertRaisesRegex(ValueError, key):
            self.check(**options)

    def test_turn_failure_before_launch_or_user_files(self):
        helper = Mock()
        values = dict(AC6VR_HUD_DELTA='3', AC6VR_TEST_MOVING_SEAT='1', AC6VR_TEST_SEAT_HUD_TURN='1')
        with patch.object(route.os, 'environ', values), patch.object(route, 'preflight') as probe, \
             patch.object(route, 'backup_generation') as backup, patch.object(route, 'DesktopTurn') as desktop, \
             patch.object(route.subprocess, 'Popen') as launch:
            with self.assertRaisesRegex(ValueError, 'AC6VR_TEST_SEAT_HUD_TURN=1 requires AC6VR_HUD_DELTA=2'):
                route.live_once([], None, helper, None)
            for step in (helper.is_file, probe, backup, desktop, launch):
                step.assert_not_called()

    def test_native_strafe(self):
        self.check(TEST_NATIVE_STRAFE=0)
        valid = dict(TEST_NATIVE_STRAFE=1, TEST_MOVING_SEAT=1, HUD_DELTA=2,
                     TEST_SEAT_HUD_MS=5900, TEST_STRAFE_AD='LEFT_RIGHT_ONLY')
        self.check(trainer=True, **valid)
        self.check(trainer=True, **{**valid, 'TEST_STRAFE_AD': 'PROBE_DEFAULT'})
        self.reject('TEST_NATIVE_STRAFE.*trainer-reference', **valid)
        for key, bad in [('TEST_NATIVE_STRAFE', 'yes'), ('TEST_MOVING_SEAT', 0), ('HUD_DELTA', 3),
                         ('TEST_SEAT_HUD_MS', 5901), ('TEST_STRAFE_AD', '0')]:
            self.reject('TEST_NATIVE_STRAFE', trainer=True, **{**valid, key: bad})
        for key in ('TEST_STATIC_SEAT', 'TEST_MOUNT_SEAT', 'TEST_SEAT_HUD_TURN'):
            for value in (0, 1):
                self.reject('TEST_NATIVE_STRAFE.*'+key+' unset', trainer=True, **{**valid, key: value})
        for key in ('TEST_MOVING_SEAT', 'HUD_DELTA', 'TEST_SEAT_HUD_MS', 'TEST_STRAFE_AD'):
            self.reject('TEST_NATIVE_STRAFE', trainer=True, **{k:v for k,v in valid.items() if k != key})

    def test_old_addon_cannot_be_used_for_observation(self):
        legacy = b'AC_TEST_SELECT_YES AC TEST OPERATION combat window'
        with patch.object(route.os, 'environ', {'AC6VR_TEST_NATIVE_STRAFE':'1'}), \
             patch.object(route.sys, 'flags', Mock(isolated=1, dont_write_bytecode=1)), \
             patch.object(route.os, 'name', 'nt'), patch.object(route, 'file_hash', return_value='same'), \
             patch.object(Path, 'read_bytes', return_value=legacy) as binary, \
             patch.object(route.subprocess, 'run', return_value=Mock(returncode=0)) as process, \
             patch.object(route, 'snapshot', return_value='valid'):
            with self.assertRaisesRegex(ValueError, 'native comparison not deployed'):
                route.preflight(None)
            process.assert_not_called()
            binary.return_value = legacy + b' AC TEST native strafe observe-only armMs=5900 cameraWrite=0'
            self.assertEqual(route.preflight(None), 'valid')

    def test_normal_modes(self):
        self.check()
        self.check(TEST_STATIC_SEAT=1)
        self.check(TEST_MOVING_SEAT=1)
        self.check(TEST_SEAT_HUD_TURN=0, HUD_DELTA=0, TEST_PART_LAG=0)
        for mode in range(1, 6):
            self.check(HUD_DELTA=mode)
        self.check(HUD_DELTA=3, HUD_DISTANCE_WHITE=1, HUD_DISTANCE_112=1)
        self.check(HUD_DELTA=4, HUD_GAUGE_PIXELS=1)
        self.check(HUD_DELTA=5, HUD_GAUGE_STAGES=1, HUD_GAUGE_JOINT=1)
        self.check(HUD_DELTA=5, HUD_GAUGE_STAGES=1, HUD_DISTANCE_WHITE=1)

    def test_turn_and_timed_samples(self):
        valid = dict(TEST_MOVING_SEAT=1, TEST_SEAT_HUD_TURN=1, HUD_DELTA=2)
        self.check(**valid)
        for key, bad in [('TEST_MOVING_SEAT', 0), ('TEST_SEAT_HUD_MS', 5100),
                         ('TEST_SEAT_HUD_TURN', 'true'), ('HUD_DELTA', 1), ('HUD_DELTA', 3)]:
            self.reject('TEST_SEAT_HUD_TURN', **{**valid, key: bad})
        for seat in ('TEST_STATIC_SEAT', 'TEST_MOVING_SEAT'):
            for mode in range(2, 6):
                for ms in (4000, 5600, 8899):
                    self.check(HUD_DELTA=mode, TEST_SEAT_HUD_MS=ms, **{seat: 1})
        for ms in (3999, 8900, '４０００', '04000', '+5000'):
            self.reject('TEST_SEAT_HUD_MS', TEST_STATIC_SEAT=1, TEST_SEAT_HUD_MS=ms, HUD_DELTA=2)
        self.reject('TEST_SEAT_HUD_MS', TEST_SEAT_HUD_MS=5000, HUD_DELTA=2)
        self.reject('TEST_SEAT_HUD_MS', TEST_STATIC_SEAT=1, TEST_SEAT_HUD_MS=5000, HUD_DELTA=1)

    def test_seat_exclusivity(self):
        self.check(TEST_MOUNT_SEAT=1)
        for height in (9100, 9150, 9300, 9375, 9424):
            self.check(TEST_MOUNT_SEAT=1, TEST_MOUNT_HEIGHT_MM=height)
        self.reject('MOUNT_HEIGHT_MM', TEST_MOUNT_HEIGHT_MM=9100)
        self.reject('MOUNT_HEIGHT_MM', TEST_MOUNT_SEAT=1, TEST_MOUNT_HEIGHT_MM=9200)
        for value in (0, 1):
            self.reject('TEST_STATIC_SEAT', TEST_STATIC_SEAT=value, TEST_MOVING_SEAT=1)
            self.reject('TEST_MOUNT_SEAT', TEST_MOVING_SEAT=value, TEST_MOUNT_SEAT=1)
            self.reject('TEST_MOUNT_SEAT', TEST_STATIC_SEAT=value, TEST_MOUNT_SEAT=1)

    def test_subprobes(self):
        self.reject('HUD_DELTA', HUD_DELTA=6)
        self.reject('DISTANCE_WHITE', HUD_DELTA=2, HUD_DISTANCE_WHITE=1)
        self.reject('DISTANCE_112', HUD_DELTA=3, HUD_DISTANCE_112=1)
        self.reject('GAUGE_PIXELS', HUD_DELTA=5, HUD_GAUGE_PIXELS=1)
        self.reject('GAUGE_STAGES', HUD_DELTA=4, HUD_GAUGE_STAGES=1)
        self.reject('GAUGE_JOINT', HUD_DELTA=5, HUD_GAUGE_JOINT=1)
        self.reject('PART_SHAPES', TEST_PART_SHAPES=1)
        self.reject('PART_LAG', TEST_MOVING_SEAT=1, TEST_PART_LAG=1)
        self.check(TEST_PART_LAG=1, TEST_MOVING_SEAT=1, TEST_CORE_PASSES=1, TEST_PART_SHAPES=1)
        for mode in ('LEFT_RIGHT_ONLY', 'PROBE_DEFAULT'):
            self.check(TEST_MOVING_SEAT=1, TEST_STRAFE_AD=mode, trainer=True)
            self.reject('STRAFE_AD', TEST_STRAFE_AD=mode, trainer=True)
            self.reject('trainer-reference', TEST_MOVING_SEAT=1, TEST_STRAFE_AD=mode)
        self.reject('STRAFE_AD', TEST_STRAFE_AD='left', TEST_MOVING_SEAT=1, trainer=True)


if __name__ == '__main__':
    unittest.main()
