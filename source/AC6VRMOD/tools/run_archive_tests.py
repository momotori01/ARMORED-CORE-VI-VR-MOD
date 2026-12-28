"""Read the fixed archive fixtures required by the optional AC6VR test cases.

Run with python -I -B. Each child uses its own process and scratch space.
No test is discovered by searching for the newest recording.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


CASES = {
    'ac_test_camera_stages': ('ac-test-20261222-081854-55540',
                              'ac-test-20261222-072005-33128',
                              'ac-test-20261222-084406-53000'),
    'ac_test_capture_wait': None,
    'ac_test_hud_height': ('ac-test-20261222-033447-52932',
                           'ac-test-20261222-035552-16416',
                           'ac-test-20261222-042150-55632',
                           'ac-test-20261222-053758-19392',
                           'ac-test-20261222-061702-21276',
                           'ac-test-20261222-064545-50348',
                           'ac-test-20261222-072005-33128',
                           'ac-test-20261222-081854-55540'),
    'ac_test_marker_alignment': '.',
    'ac_test_native_stop': 'ac-test-20261222-080850-35620',
    'ac_test_reticle_layer': 'ac-test-20261222-033447-52932',
    'ac_test_seat_displacement': '.',
    'ac_test_seat_hud': 'ac-test-20261222-033447-52932',
    'ac_test_strafe_acceptance': 'ac-test-20261222-084406-53000',
    'coop_mission_stage_trace': None,
    'garage_focus_archive': None,
    'garage_overlay_warp': None,
    'garage_position_review': None,
    'garage_selection_review': None,
    'garage_vertex_review': None,
    'marker_gap': None,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('project',type=Path)
    parser.add_argument('out',type=Path)
    args=parser.parse_args()
    project=args.project.resolve(strict=True)
    root=(project/'offline/addons').resolve(strict=True)
    out=args.out.resolve()
    if root==out or root in out.parents:
        parser.error('results must be separate from archived fixtures')
    out.mkdir(parents=True,exist_ok=False)
    env=dict(os.environ,AC6_MENU_ARCHIVE=str(root),AC6_OVERLAY_ARCHIVES=str(root),
             AC6_PAUSE_ARCHIVES=str(root),AC6_CAPTURE_ARCHIVES=str(root),OPENBLAS_NUM_THREADS='1',
             AC6_OFFLINE_53000=str(root/'ac-test-20261222-084406-53000'),
             AC6_POSITION_ARCHIVE=str(root/'ac-test-20261222-065434-36356'),
             AC6_VERTEX_ARCHIVE=str(root/'ac-test-20261222-061410-50280'))
    rows=[]
    for name,suffix in CASES.items():
        filename='test_'+name+'.py'
        cmd=[sys.executable,'-I','-B','-X','utf8',str(project/'tests'/filename)]
        fixtures = suffix if isinstance(suffix,tuple) else ((suffix,) if suffix else ())
        tail=[str(root/item) for item in fixtures]
        if name=='ac_test_strafe_acceptance':
            tail.insert(0,'--recording')
        trailing = name in {'ac_test_native_stop','ac_test_camera_stages','ac_test_hud_height'}
        cmd+=['-v',*tail] if trailing else [*tail,'-v']
        with tempfile.TemporaryDirectory(dir=out) as sandbox:
            result=subprocess.run(cmd,cwd=sandbox,env=dict(env,TMP=sandbox,TEMP=sandbox,TMPDIR=sandbox),
                                  stdout=subprocess.PIPE,stderr=subprocess.STDOUT,encoding='utf8',errors='replace')
        log=result.stdout
        (out/(filename+'.log')).write_text(log,encoding='utf8')
        ran=re.search(r'^Ran (\d+) tests? in ',log,re.M)
        count=int(ran[1]) if ran else 0
        passed=bool(result.returncode==0 and count and re.search('^OK$',log,re.M)
                    and 'skipped=' not in log)
        rows.append(dict(module=filename,tests=count,all_passed=passed))
        print(filename,count,'OK' if passed else 'FAILED',flush=True)
    summary=dict(modules=rows,tests=sum(r['tests'] for r in rows),
                 failed_modules=sum(not r['all_passed'] for r in rows))
    (out/'summary.json').write_text(json.dumps(summary,indent=2),encoding='utf8')
    print('tests',summary['tests'],'failed_modules',summary['failed_modules'])
    return int(summary['failed_modules']>0)


if __name__=='__main__':
    raise SystemExit(main())
