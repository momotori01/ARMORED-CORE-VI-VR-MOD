from pathlib import Path
import sys
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import ac_test_exterior as audit


class Exterior(unittest.TestCase):
    def setUp(self):
        self.trials={27:(61,3,4,4)}
        frame=dict(frame='27',modelHint='8070',generation='61',rtCount='5',
                   ownerKnown='0',uploadLinked='1',targetKnown='1',viewKnown='1',
                   incomplete='0',partial='0',depthFmt='19',rtW='1920',depthW='1920',vw='1920',
                   rtH='1080',depthH='1080',vh='1080',vx='0',vy='0',list='1',draw='7',suppressed='1')
        self.rows=[dict(frame,vs=vs,ps=vs,part=part,rtCount='1' if vs=='Velo' else '5',
                        rtFmt='34' if vs=='Velo' else '24')
                   for vs,part in audit.MAIN]
        self.rows.extend([dict(frame,rtCount='0',suppressed='0'),
                          dict(frame,generation='84',modelHint='1010',suppressed='0'),
                          dict(frame,generation='62',suppressed='0'),
                          dict(frame,frame='28',suppressed='0')])

    def test_passes(self):
        self.assertEqual(audit.verify(self.rows,self.trials)['sample_draws'],11)
        for row in self.rows:
            if row.get('vs')=='Dpt':
                row.update(vs='DptA',ps='DptA')
        self.assertEqual(audit.verify(self.rows,self.trials)['sample_draws'],11)

    def test_one_omission_or_extra(self):
        for i,r in enumerate(self.rows):
            with self.subTest(row=i),self.assertRaises(ValueError):
                audit.verify([*self.rows[:i],dict(r,suppressed=str(1-int(r['suppressed']))),*self.rows[i+1:]],self.trials)

    def test_gaps(self):
        for rows in ([],self.rows[1:],self.rows+[self.rows[0]],self.rows[:-4]):
            with self.assertRaises(ValueError):
                audit.verify(rows,self.trials)

    def test_wrong_surface(self):
        for key in ('depthFmt','viewKnown','uploadLinked','vh','targetKnown','partial'):
            with self.subTest(key=key),self.assertRaises(ValueError):
                audit.verify([{**self.rows[0],key:'2'},*self.rows[1:]],self.trials)


if __name__=='__main__':
    unittest.main()
