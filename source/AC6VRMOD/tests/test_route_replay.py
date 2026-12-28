"""Independent, synthetic offline checks. Requires NumPy and Pillow only."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import check_test_route as route


SCREENS = ('garage_design garage_design design_assembly design_assembly '
           'assembly_rb assembly_rb question_no question_yes question_yes '
           'assembly_rb black unknown training_hud training_hud').split()
EXAMPLES = [1, 3, 5, 7, 8, 13]


def observe(labels, pitch=600):
    state = route.Route()
    for k, label in enumerate(labels):
        fov = 28 if label == route.GARAGE else 45 if label in (route.HUD,route.UNKNOWN) else 45.48
        state.observe(label,k*pitch,fov)
    return state


def fake_refs():
    # Random contrast landmarks; no captured glyphs, model or scene.
    rng = np.random.default_rng(75)
    refs = {}
    for name in route.NAMES:
        a = np.zeros((360,640,3),np.uint8)
        if name == route.GARAGE:
            a[45:58,38:52] = 110
        if name == route.DESIGN:
            a[45:58,169:180] = 110
        if name == route.ASSEMBLY:
            a[68:80,40:50] = 110
        if name in (route.YES,route.NO):
            a[189:204,205:300] = 150 if name == route.YES else 80
            a[189:204,335:430] = 150 if name == route.NO else 80
        for box in route.REGIONS[name]:
            dest = route.crop(a,box)
            dest[:] = rng.choice([40,220], size=dest.shape[:2]+(1,))
        refs[name] = a
    refs[route.BLACK] = np.zeros_like(a)
    refs[route.UNKNOWN] = np.full_like(a,105)
    return refs


def fake_files(root, recorded=False):
    refs = fake_refs()
    frames = ['frame ms image coreFrame clockMs qpc ticket'.split()]
    poses = ['frame ms qpc coreFrame valid reads writes px py pz rx ry rz ux uy uz fx fy fz verticalRad'.split()]
    labels = SCREENS
    if recorded:
        labels = (SCREENS[:2]+['press']+SCREENS[2:6]+[route.ASSEMBLY,route.NO,route.YES,
                  'fade',route.BLACK,route.UNKNOWN,route.HUD,route.HUD])
        refs['press'] = refs[route.GARAGE].copy()
        route.crop(refs['press'],route.REGIONS[route.GARAGE][1])[:] = 80
        refs['fade'] = refs[route.ASSEMBLY]//2
    for n, label in enumerate(labels,1):
        ms = n*600
        frame = ms//50 if recorded else n
        core, clock, qpc = 20+frame, 5000+ms, ms*1000
        ticket = clock+75
        frames.append([frame,ms,n,core,clock,qpc,ticket])
        fov = 28 if label in (route.GARAGE,'press') else 45 if label in (route.HUD,route.UNKNOWN) else 45.48
        for i in range(poses[-1][0]+1 if len(poses)>1 else 1,frame+1):
            t = i*50 if recorded else ms
            poses.append([i,t,t*1000,20+i,1,1,1,0,0,0,1,0,0,0,1,0,0,0,1,np.radians(fov)])
        stem = root/f'manual-{n:04d}'
        Image.fromarray(refs[label]).save(stem.with_suffix('.ppm'))
        stem.with_suffix('.txt').write_text(f'{core}\n{ticket}\n{qpc}\n{clock}\n',encoding='ascii')
    for name, data in (('manual-frames', frames),('manual-camera',poses),
                       ('menu-origin',[['coreFrame','clockMs'],[20,5000]])):
        with (root/(name+'.tsv')).open('w',newline='') as stream:
            csv.writer(stream,delimiter='\t').writerows(data)
    if recorded:
        buttons = 'R3 L3 RB LB A B X Y up down left right start back'.split()
        actions = {1750:'A',3200:'A',4500:'LB',5000:'RB',5550:'left',6200:'A'}
        with (root/'manual-steam.tsv').open('w',newline='') as stream:
            writer = csv.writer(stream,delimiter='\t')
            writer.writerow('frame ms qpc coreFrame phase phase_ms status LX LY RX RY'.split()+buttons)
            for pose in poses[1:]:
                t = pose[1]
                key = actions.get(t,actions.get(t-50))
                writer.writerow(pose[:4]+['menu',t,'ok',0,0,0,0]+[int(b==key) for b in buttons])


class TestRoute(unittest.TestCase):
    def test_recorded_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref = Path(tmp)
            root = ref/'second'
            root.mkdir()
            fake_files(ref)
            fake_files(root,True)
            def audit():
                return route.replay(root,ref,EXAMPLES,recorded_inputs=True)
            with self.assertRaises(ValueError):
                route.replay(root,ref,EXAMPLES)
            with self.assertRaises(ValueError):
                route.replay(ref,ref,EXAMPLES,recorded_inputs=True)
            result = audit()
            self.assertEqual(result['result'],'recorded')
            self.assertFalse(result['eligible_for_input'])
            self.assertEqual(result['unresolved_images'],[3,11])
            self.assertEqual(result['hud'],[14,15])
            self.assertEqual(result['observations'][-1]['stable_images'],1)
            self.assertEqual(result['observations'][2]['after'],8)
            for n in (3,8,9,10,11,12,14):
                with self.subTest(image=n):
                    frame = root/f'manual-{n:04d}.ppm'
                    original = frame.read_bytes()
                    frame.write_bytes((root/'manual-0013.ppm').read_bytes())
                    with self.assertRaises(ValueError):
                        audit()
                    frame.write_bytes(original)
            path = root/'manual-steam.tsv'
            data = list(route.tsv(root,'manual-steam'))
            for t,key,value in [(1750,'qpc','1'),(1750,'ms','1800'),(1750,'phase_ms','0'),
                                (1750,'phase','combat'),(1750,'status','partial'),(5000,'A','1'),
                                (5000,'RB','0'),(5550,'left',''),(1750,'LX','.98'),(50,'A','1')]:
                with self.subTest(t=t,key=key):
                    rows = [dict(r) for r in data]
                    rows[t//50-1][key] = value
                    if key=='RB':
                        rows[t//50][key] = value
                    with path.open('w',newline='') as stream:
                        writer = csv.DictWriter(stream,fieldnames=data[0],delimiter='\t')
                        writer.writeheader()
                        writer.writerows(rows)
                    with self.assertRaises(ValueError):
                        audit()

    def test_positive_and_fov_only(self):
        self.assertEqual(observe(SCREENS).state,route.HUD)
        self.assertEqual(observe(SCREENS[:-1]).state,'loading')
        self.assertEqual(observe(SCREENS[:-2]+[route.UNKNOWN]*4).state,'loading')

    def test_order(self):
        for chain in (SCREENS[2:], SCREENS[:6]+SCREENS[7:],
                      SCREENS[:8]+SCREENS[9:], SCREENS[:10]+SCREENS[11:],
                      SCREENS[:5]+[route.UNKNOWN], SCREENS[:11]+[route.DESIGN],
                      SCREENS[:10]+[route.ASSEMBLY], SCREENS+[route.ASSEMBLY]):
            with self.assertRaises(ValueError):
                observe(chain)
        with self.assertRaises(ValueError):
            observe(SCREENS,1600)

    def test_camera(self):
        for fov in (None,28,45.48):
            state = observe(SCREENS[:-2])
            with self.assertRaises(ValueError):
                state.observe(route.HUD,12*600,fov)
            self.assertEqual(state.state,'stopped')
        with self.assertRaises(ValueError):
            observe(SCREENS[:-2]+[route.UNKNOWN]*55)

    def test_landmarks(self):
        refs = fake_refs()
        for k, image in refs.items():
            self.assertEqual(route.identify(image,refs),k)
        x = refs[route.YES].copy()
        x[189:204,205:300] = 80
        self.assertEqual(route.identify(x,refs),route.UNKNOWN)
        for label, box in ((route.YES,route.PROMPT),(route.ASSEMBLY,route.REGIONS[route.ASSEMBLY][-1]),
                           (route.HUD,route.REGIONS[route.HUD][-1])):
            x = refs[label].copy()
            route.crop(x, box)[:] = 0
            self.assertEqual(route.identify(x,refs),route.UNKNOWN)

    def test_offline_replay(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            fake_files(root)
            baseline = set(root.iterdir())
            self.assertEqual(route.replay(root,root,EXAMPLES)['checked'],len(SCREENS))
            self.assertEqual(set(root.iterdir()),baseline)
            for name,old,new in [('manual-frames.tsv','600000','600001'),
                                 ('manual-camera.tsv','600000','600001'),
                                 ('manual-0001.txt','600000','600002'),
                                 ('menu-origin.tsv','5000','6000')]:
                path = root/name
                text = path.read_text()
                path.write_text(text.replace(old,new,1))
                with self.assertRaises(ValueError):
                    route.replay(root,root,EXAMPLES)
                path.write_text(text)

    def test_prior_stalled(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            refs = fake_refs()
            for i, k in enumerate((route.ASSEMBLY, route.ASSEMBLY, route.UNKNOWN), 1):
                p = Image.fromarray(refs[k]).resize((1920,1080),Image.Resampling.NEAREST)
                p.save(root/f'inspect-{i:03d}.ppm')
            report = route.inspect_labels(root,refs)
            self.assertEqual(report['labels'],{route.ASSEMBLY:2, route.UNKNOWN:1})
            self.assertEqual(report['runs'][-1],dict(first=3,label=route.UNKNOWN))


if __name__ == '__main__':
    unittest.main()
