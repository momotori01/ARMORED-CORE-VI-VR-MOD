import runpy,struct,unittest
from pathlib import Path

M = runpy.run_path(str(Path(__file__).resolve().parents[1]/'tools'/'ac_test_distance_dual.py'))
join,decode=M['join'],M['decode']
WHITE=0xffffffff

class TestDual(unittest.TestCase):
    def setUp(self):
        # Expected sequence: frame sides and a low-opacity background.
        # Later the glyph replaces the centre of the darkener.
        self.a={100:(0,0x404040),103:(0,0x404040)}
        self.b={101:(0,0x808080)}
        self.c={100:(WHITE,0x40808080),101:(WHITE,0x99999999),
                102:(WHITE,0x99999999),103:(WHITE,0x40808080)}
        self.d={101:(0x99999999,0x40c0c0c0)}
        self.final={100:(0x404040,0x40808080),101:(0x808080,0x40c0c0c0),
                    102:(0,0x99999999),103:(0x404040,0x40808080)}

    def audit(self):
        return join((self.a,self.b,self.c,self.d),self.final.__getitem__)

    def test_transmission(self):
        info,p=self.audit()
        self.assertTrue(info['warp_ready'])
        self.assertFalse(info['allowed'] or info['removed_from_hud'])
        self.assertEqual(p[102],(0x66000000,0x99999999,3))
        self.assertEqual(p[101],(0xbf808080,0x40c0c0c0,1))
        self.assertEqual(p[100],(0xbf404040,0x40808080,2))

    def test_veto(self):
        for change in ('underlay','post','white_before','unrelated','only_black','nonlinear'):
            self.setUp()
            if change=='underlay': self.a[100]=(8,0x404040)
            if change=='post': self.final[102]=(0x000011,0x99999999)
            if change=='white_before': self.c[102]=(0x44444444,0x99999999)
            if change=='unrelated': del self.c[102]
            if change=='only_black': del self.c[100]
            if change=='nonlinear':
                self.c[102]=(WHITE,0x99000000)
                self.final[102]=(0,0x99000000)
            info,p=self.audit()
            self.assertFalse(p or info['warp_ready'] or info['allowed'],change)

    def test_discontinuity(self):
        self.c[101]=(WHITE,0x99999998)
        with self.assertRaises(ValueError):self.audit()

    def test_identity_and_order(self):
        mask=int(M['R']['key'](self.c),16)
        raw=M['H'].pack(b'AC6WHT01',9493,61,13,1920,1080,110,4,219224423277,mask)
        raw+=b''.join(M['P'].pack(i,a,b) for i,(a,b) in self.c.items())
        verify=lambda packet:decode(packet,True,110,(9493,219224423277,13))
        self.assertEqual(verify(raw),self.c)
        for offset in (0,8,12,16,20,24,28,32,36,44,52):
            temp=bytearray(raw);temp[offset]^=1
            with self.assertRaises(ValueError):verify(temp)

if __name__=='__main__':unittest.main()
