import os
import sys
from pathlib import Path
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import coop_mission_stage_trace as trace


@unittest.skipUnless(os.getenv('AC6_MENU_ARCHIVE'),'set AC6_MENU_ARCHIVE to local completed archives')
class ArchiveReplay(unittest.TestCase):
    def run_path(self,name):
        return Path(os.environ['AC6_MENU_ARCHIVE'])/('ac-test-20261222-'+name)

    def replay(self,name,result):
        record=trace.inspect(self.run_path(name))
        self.assertFalse(record['normal_mission_confirmed'])
        self.assertEqual(record['result'],result)
        return record

    def test_highlight_is_not_a_launch(self):
        data=self.replay('042150-55632','training_recorded')
        self.assertEqual(data['verified_steps'][:6],[[5306,'UP'],[5347,'OPERATION'],[5402,'UP'],
                         [5460,'AC_TEST'],[5512,'AC_TEST_SELECT_YES'],[5568,'AC_TEST_CONFIRM']])
        row=data['trace'][5]
        self.assertEqual((row['frame'],row['highlight'],row['allowed'],row['stage'],
                         row['consumed'],row['accepted']),(5402,'mission','AC_TEST',1,'UP',True))
        self.assertEqual((data['first_hud'],data['accepted_frame'],data['window_frame']),(5968,9732,9739))

    def test_distinct_timing(self):
        data=self.replay('035552-16416','training_recorded')
        self.assertEqual((data['first_hud'],data['accepted_frame'],data['window_frame']),(5455,9388,9398))

    def test_manual_controls(self):
        data=self.replay('023414-59236','training_recorded')
        self.assertEqual((data['accepted_frame'],data['menu_camera_rows'],data['combat_camera_rows']),
                         (6545,2025,3381))
        self.assertEqual(data['menu_edges'][:6],[[4783,'A'],[4807,'A'],[4918,'LB'],[4992,'RB'],
                                                [5034,'left'],[5070,'A']])

    def test_unconfirmed_capture(self):
        data=self.replay('035229-51776','training_incomplete')
        row=data['trace'][-1]
        self.assertEqual((row['frame'],row['consumed'],row['allowed'],row['accepted']),
                         (9446,'CAPTURE','TRAINER_RESUME',False))
        self.assertNotIn('accepted_frame',data)
        data=self.replay('041024-30348','training_incomplete')
        self.assertEqual(data['verified_steps'],[])

    def test_foreign_receipt(self):
        path=self.run_path('042150-55632')
        original=Path.read_text
        def read(file,*args,**kwargs):
            if file==path/'ac-test.start.used':
                return '18146468'
            return original(file,*args,**kwargs)
        with patch.object(Path,'read_text',read), self.assertRaisesRegex(ValueError,'start ticket mismatch'):
            trace.inspect(path)

    def test_absent_ack(self):
        path=self.run_path('042150-55632')
        log=(path/'AC6VR.log').read_text(encoding='utf8',errors='replace')
        with self.assertRaisesRegex(ValueError,'missing native step acceptance'):
            trace.operation(path,log.replace('Inspection accepted one step on frame 5402',''))

if __name__=='__main__':
    unittest.main()
