"""Offline menu review by default. --live --pid N attaches with a caller-owned lease.
Only --live-once reserves the desktop and launches one offline OPERATION recording.
Only that launch may request foreground once for its own game window. No global input.
"""
import argparse
import ctypes
from contextlib import contextmanager
from dataclasses import dataclass
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

import numpy as np
from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
ADDONS = ROOT/'offline'/'addons'
GAME_CLASS = 'ARMORED CORE VI FIRES OF RUBICON'
FILETIME_EPOCH = 116444736000000000
STATES = ('design', 'operation', 'mission', 'test', 'no', 'yes')
STAGES = ('OPERATION', 'OPERATION', 'AC_TEST', 'AC_TEST', 'AC_TEST_SELECT_YES', 'AC_TEST_CONFIRM', 'LOCKED')
REGIONS = ((87,45,165,33), (147,140,172,31), (147,520,186,32),
           (541,139,138,33), (540,332,140,27), (87,743,228,34))
DIALOG = ((854,467,212,61), (741,576,58,34), (1129,576,46,34))
ROWS = ((99,125,242,62), (147,506,186,48), (541,126,138,52), (495,331,180,36))
CHOICES = ((974,554,338,75), (608,554,338,75))
VERBS = ('UP','OPERATION','UP','AC_TEST','AC_TEST_SELECT_YES','AC_TEST_CONFIRM')
HEADER = b'P6\n1920 1080\n255\n'
# Pin only the reviewed menu regions. Reference images remain on this PC.
REFERENCE = 'ce4847d6e0c10ffbe824eb8469003af41814f177ad84b3ab66670a0ed8f5be71'


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def crop(image, rect):
    x,y,w,h = rect
    return image[y:y+h,x:x+w]


def read_image(path):
    require(not path.is_symlink() and path.stat().st_size == len(HEADER)+1920*1080*3, 'invalid image size')
    data = path.read_bytes()
    require(data.startswith(HEADER), 'expected native 1920x1080 P6')
    return np.frombuffer(data, np.uint8, offset=len(HEADER)).reshape(1080,1920,3)


def matches(a, b, threshold=.90):
    x, y = a.mean(2).ravel(), b.mean(2).ravel()
    if min(x.std(),y.std()) < 7 or min(x.max(),y.max()) < 160:
        return False
    x -= x.mean()
    y -= y.mean()
    return (x*y).mean() >= threshold*x.std()*y.std()


def readable(a):
    s = a.sum(2)
    return (s>495).sum()>=64 and (s<360).sum()>=64


def reference(folder):
    regions = []
    digest = hashlib.sha256()
    for n in (1,4,5,7,8):
        image = read_image(folder/f'inspect-{n:03}.ppm')
        parts = [crop(image,b).copy() for b in (DIALOG if n==8 else REGIONS)]
        for part in parts:
            digest.update(part.tobytes())
        regions.append(parts)
    require(digest.hexdigest()==REFERENCE, 'unreviewed OPERATION reference')
    return regions


def identify(image, refs):
    if image.mean()<25:
        if not all(matches(crop(image,b),r,.94) for b,r in zip(DIALOG,refs[4])):
            return None
        left = np.median(crop(image,(614,575,276,37)))
        right = np.median(crop(image,(1005,575,276,37)))
        lit = crop(image,(720 if left>right else 1100,580,20,28)).sum(2)
        if (lit>=345).mean()>=.9 and max(left,right)>125 and min(left,right)<110 and abs(left-right)>42:
            return 'yes' if left>right else 'no'
        return None
    # Distinguish the active row, the title and the row-specific description.
    # The two menu rows remain visible together, including when unselected.
    medians = [np.median(crop(image,b)) for b in ROWS]
    active = [i for i,m in enumerate(medians) if m>80]
    if len(active)!=1:
        return None
    i = active[0]
    if any(m>70 for j,m in enumerate(medians) if j!=i):
        return None
    if all(matches(crop(image,REGIONS[k]),refs[i][k]) for k in (0,i+1,5)):
        return STATES[i]
    return None


@dataclass(frozen=True)
class Ticket:
    number: int
    frame: int
    tick: int
    stage: str

    @property
    def stem(self):
        return f'inspect-{self.number:03}'

    @property
    def request(self):
        return f'{self.stem}-{self.tick}.req'


def ticket(folder,n,trainer=False):
    path = folder/f'inspect-{n:03}.txt'
    require(not path.is_symlink() and path.stat().st_size<96,'invalid ticket file')
    m = re.fullmatch(rb'([1-9]\d{0,9})\n([1-9]\d{0,19})\n([A-Z_]+)\n', path.read_bytes())
    require(m and 1<=n<=(80 if trainer else 40),'invalid ticket')
    return Ticket(n,int(m[1]),int(m[2]),m[3].decode('ascii'))


def boxes(step):
    return (ROWS[step],) if step<4 else (DIALOG[0],CHOICES[step-4])


# Optional stationary trainer experiment. The original Japanese UI is
# recognized locally. Never fall back to a partially matching menu.
TRAINER_SHA256 = '813e0aee708a1589fb3d3cdfdccb75b8d038b1ddc148f7559bda5fe2406fca49'
HUD_AREAS = ((120,840,360,74),(675,906,570,32))
PAUSE_AREAS = ((81,39,174,54),(114,123,498,126))
SETTING_AREAS = ((843,426,234,48),(1020,510,264,117))
LIST_AREAS = ((768,348,390,129),(810,510,330,123))
LIST_TEXT = ((308,120,25,10),(260,144,115,10),(304,178,41,8),(312,195,20,8))
LIST_BANDS = ((224,176,184,12),(224,192,184,11))
TRAINER = (
    ('TRAINER_HUD', 'hud', HUD_AREAS),
    ('TRAINER_PAUSE', 'hud', HUD_AREAS),
    ('TRAINER_ENEMY_ROW', 'pause_assembly', PAUSE_AREAS),
    ('TRAINER_OPEN_ENEMY', 'pause_enemy', PAUSE_AREAS),
    ('TRAINER_OPEN_LIST', 'none_on', SETTING_AREAS),
    ('TRAINER_PICK_ROW', 'list_none', LIST_AREAS),
    ('TRAINER_SET', 'list_trainer', LIST_AREAS),
    ('TRAINER_AI_ROW', 'trainer_on', SETTING_AREAS),
    ('TRAINER_AI_OFF', 'trainer_ai_on', SETTING_AREAS),
    ('TRAINER_APPLY', 'trainer_ai_off', SETTING_AREAS),
    ('TRAINER_BACK', 'trainer_ai_off', SETTING_AREAS),
    ('TRAINER_RESUME', 'pause_enemy', PAUSE_AREAS),
    ('TRAINER_DONE', 'target_candidate', ()),
)


def trainer_reference(folder):
    seen = {}
    digest = hashlib.sha256()
    header = b'P6\n640 360\n255\n'
    for n in (70,71,73,75,76,77,78,79,80,82,83,84,85):
        path = folder/f'manual-{n:04}.ppm'
        require(not path.is_symlink() and path.stat().st_size==len(header)+640*360*3,
                'missing trainer reference')
        data = path.read_bytes()
        require(data.startswith(header), 'trainer reference header')
        pixels = np.frombuffer(data,np.uint8,offset=len(header)).reshape(360,640,3)
        digest.update(pixels)
        seen[n] = pixels
    require(digest.hexdigest()==TRAINER_SHA256, 'unreviewed trainer reference')
    return seen


def signature(image,areas):
    h = 14695981039346656037
    for area in areas:
        for b in crop(image,area).tobytes():
            h = ((h ^ b)*1099511628211) & 0xffffffffffffffff
    return f'{h:016x}'


def trainer_match(first,second,box,threshold=.95):
    x,y = (crop(im,box).mean(2).ravel() for im in (first,second))
    if min(x.std(),y.std())<7 or min(np.ptp(x),np.ptp(y))<40:
        return False
    x -= x.mean()
    y -= y.mean()
    return (x*y).mean() >= threshold*x.std()*y.std()


def landing_spark(native):
    # 45352/42: a single amber particle above the bracket. Check the native
    # pixels too: an isolated red dot or a partial bracket is not a particle.
    if native.shape!=(1080,1920,3):
        return False
    r,g,b=crop(native,(876,450,168,165)).astype(np.int16).transpose(2,0,1)
    red=(r>100)&(r-g>65)&(r-b>60)
    y,x=np.nonzero(red)
    if len(x)!=8 or np.ptp(x)!=2 or np.ptp(y)!=2:
        return False
    i,j=y.min(),x.min()
    if not (6<=i<=27 and 84<=j<=114) or red[i+1,j+1]:
        return False
    amber=(r>=200)&(r-g>=45)&(g-b>=40)&(b<95)
    return bool(amber[i:i+3,j:j+3].all())


def trainer_label(native,refs,arrival,*,report_settling=False,report_spawn=False):
    # The 640x360 reference samples the central texel of each 3x3 block.
    if native.dtype!=np.uint8 or native.shape not in ((1080,1920,3),(360,640,3)):
        return 'unknown'
    a = native[1::3,1::3] if native.shape[0]==1080 else native

    def similar(n,box,threshold=.95):
        return trainer_match(a,refs[n],box,threshold)

    def same(n,*boxes):
        return all(similar(n,box) for box in boxes)

    def selected(first,second,margin):
        diff = np.median(crop(a,first))-np.median(crop(a,second))
        return 1 if diff>=margin else 2 if diff<=-margin else 0

    if same(71,(29,16,48,10),(51,48,60,9),(53,70,80,8),(51,131,67,11)):
        row = selected((42,47,143,10),(42,68,143,10),60)
        return ('unknown','pause_assembly','pause_enemy')[row]
    if same(75,*LIST_TEXT):
        row = selected(*LIST_BANDS,28)
        return ('unknown','list_trainer','list_none')[row]
    if same(73,(285,145,71,10),(213,175,25,10),(213,192,14,10)):
        row = selected((209,175,208,11),(209,193,208,11),30)
        actor,empty = (similar(n,(354,175,56,10)) for n in (77,73))
        on,off = (similar(n,(374,193,15,9)) for n in (73,79))
        if actor==empty or on==off or not row:
            return 'unknown'
        if empty:
            return 'none_on' if on and row==1 else 'unknown'
        if on:
            return 'trainer_on' if row==1 else 'trainer_ai_on'
        return 'trainer_ai_off' if row==2 else 'unknown'
    if not arrival.is_ac_test_hud(Image.fromarray(native)):
        return 'unknown'
    body = (309,174,22,28)
    red,green,blue = crop(a,(292,150,56,55)).astype(np.int16).transpose(2,0,1)
    marked = (red>100)&(red-green>65)&(red-blue>60)
    markers = marked.sum()
    header = (290,46,60,46)
    if not similar(70,header,.94):
        # The side scales can appear before the blue entry grid dissolves.
        # This negative observation is only usable before the first empty HUD.
        def grid(box):
            r,g,b = crop(a,box).astype(np.int16).transpose(2,0,1)
            return ((b-r>=14)&(b>g)&(g>r)).mean()>=.80
        walls = ((48,119,150,82),(433,119,150,82))
        if (report_settling and not markers and similar(70,body,.90)
                and similar(70,header,.50) and similar(70,(275,115,90,35),.50)
                and grid(header) and all(grid(b) and similar(70,b,.90) for b in walls)):
            return 'entry_grid'
        # As the grid clears (50872/17), isolated horizontal bands remain
        # on the header and both sides of the empty arena. Never use these
        # frames in a pair. Only the existing initial CAPTURE budget applies.
        def remnant(box):
            r,g,b=crop(a,box).astype(np.int16).transpose(2,0,1)
            dots=(b-r>=35)&(b>g)&(g>r)
            return .02<=dots.mean()<=.30 and (dots.sum(1)>=5).sum()>=2
        if (report_settling and not markers and similar(70,header,.90)
                and similar(70,body,.95) and similar(70,(275,115,90,35),.80)
                and not similar(70,(302,166,36,16),.85)
                and all(similar(70,b,.98) for b in walls)
                and remnant((290,83,60,7)) and all(remnant((x,169,150,11)) for x in (48,433))):
            return 'entry_grid'
        return 'unknown'
    # The first flare and the landing are negative observations only. The
    # arena edges and header must still match the empty, stationary arena.
    def arena():
        return (similar(70,(275,115,90,35),.90) and
                all(similar(70,b,.98) for b in ((48,119,150,82),(433,119,150,82))))
    if markers<32:
        if not similar(70,body):
            if report_spawn and (not markers or (markers==1 and landing_spark(native))) and arena():
                # No target bracket yet. Only the lower central silhouette
                # has appeared, leaving the upper part of the same ROI clear.
                change=np.abs(crop(a,body).astype(np.int16)-crop(refs[70],body)).sum(2)>90
                if (not change[:6].any() and 100<=change[8:].sum()<=320 and
                        (change[8:].sum(1)>=4).sum()>=10):
                    return 'landing_spark' if markers else 'landing'
            return 'unknown'
        if similar(70,(275,115,90,35),.90):
            return 'hud'
        # A complete combat HUD can precede the arena background settling.
        # This is still a negative observation, never a member of a HUD pair.
        return 'settling' if report_settling else 'unknown'
    if similar(85,body) and not any(similar(i,body,.85) for i in (82,83)):
        return 'target_candidate'
    if report_spawn and markers>=128 and arena():
        return 'spawn_flash'
    if report_spawn and native.shape[0]==1080 and markers<128 and arena():
        # 45352/41: bright amber plume confined to the lower centre. A red
        # reticle reaches the sides and is not eligible for this wait.
        bright=(red>=220)&(green>=190)&(blue>=100)
        if (marked[30:51,16:42].sum()==markers and
                (marked & (green-blue>=25)).sum()*5>=markers*4 and
                bright[30:51,16:42].sum()>=32):
            return 'fading_flash'
    return 'reticle_only'


def trainer_row(image,step):
    """Signed selection contrast and minimum from inspect::Trainer::approved."""
    require(2<=step<=11, 'not a trainer menu')
    pause=step in (2,3,11)
    x,y=(429,144) if pause else (834,534) if step in (5,6) else (1044,528)
    def brightness(top):
        # Native code truncates each of the two RGB means separately.
        return int(image[top:top+24,x:x+36].sum())//(24*36*3)
    delta=brightness(y)-brightness(y+(63 if pause else 51))
    return (delta if step in (2,4,6,7) else -delta), (60 if pause else 28)


def stable_resume(first,second):
    # Same per-pixel and per-area change limits as inspect::matches.
    # Both title and selected row must independently satisfy the limit.
    for box in PAUSE_AREAS:
        delta = np.abs(crop(first,box).astype(np.int16)-crop(second,box)).sum(2)
        if np.count_nonzero(delta>75)*200>delta.size:
            return False
    return True


class Trainer:
    """Only after the ordinary OPERATION route and two complete empty HUDs."""
    def __init__(self,refs,arrival):
        self.refs, self.arrival = refs,arrival
        self.step = self.wait = 0
        self.fades = 0
        self.settling = 0
        self.resume_changes = 0
        self.flash = None
        self.fading = None
        self.unmarked = []
        self.previous = None

    def observe(self,t,image):
        require(self.step<len(TRAINER) and image.shape==(1080,1920,3), 'trainer image or route')
        verb, expected, areas = TRAINER[self.step]
        require(t.stage==(verb if self.step else 'LOCKED'), 'unexpected trainer stage')
        awaiting=verb=='TRAINER_DONE' and self.previous is None
        state = trainer_label(image,self.refs,self.arrival,report_settling=verb=='TRAINER_HUD',
                              report_spawn=awaiting)
        # The game's own HUD is up, but the grid clears in a shape not known above (62604/27: one broad band).
        clearing = (verb=='TRAINER_HUD' and state=='unknown' and self.previous is None and
                    self.arrival.is_ac_test_hud(Image.fromarray(image)))
        if verb=='TRAINER_HUD' and (state=='settling' or clearing or
                                   (state=='entry_grid' and self.previous is None)):
            # Route.observe has already charged this frame to the original
            # 15-frame arrival limit. Do not extend any ticket or deadline.
            self.previous = None
            self.settling += 1
            require(self.settling<=2, 'trainer arrival did not settle')
            return 'CAPTURE'
        # Only the first two adjacent observations after RESUME qualify.
        # Do not seed a normal flash/landing sequence or a positive pair.
        if awaiting and state=='fading_flash':
            if self.wait==0:
                self.fading=t.number
            state='reticle_only'
        if awaiting and state=='landing_spark':
            require(self.wait==1 and self.fading==t.number-1, 'unconfirmed landing spark')
            state='reticle_only'
        if awaiting and state in ('hud','reticle_only','spawn_flash','landing'):
            if state=='landing':
                require(self.flash is not None and t.number-self.flash==len(self.unmarked)+1,
                        'unconfirmed trainer landing')
                # The same unmarked silhouette can persist beyond two frames.
                # Keep only its small crop, separate from the target pair. A
                # stationary sequence permits CAPTURE only, never START.
                body=crop(image,(927,522,66,84))
                if len(self.unmarked)>=2:
                    require(all(trainer_match(body,old,(0,0,66,84),.995) for old in self.unmarked),
                            'unconfirmed trainer landing')
            else:
                self.flash=t.number if state=='spawn_flash' else None
                self.unmarked.clear()
            self.wait += 1
            require(self.wait<=6, 'trainer target timeout')
            if state=='landing':
                self.unmarked.append(body.copy())
                reason='landing' if len(self.unmarked)<=2 else 'stationary_without_marker'
                print(json.dumps(dict(trainer_recapture=t.number,stage=verb,reason=reason,
                                      capture_only=True)),flush=True)
            return 'CAPTURE'
        # The target's mark can be missing for a moment after its first image (2026-12-23, run 163313-68752). That pair is
        # dropped and a new one begins, within the same six images; START still needs two in a row.
        if verb=='TRAINER_DONE' and self.previous is not None and state in ('hud','reticle_only'):
            self.previous = None
            self.flash = None
            self.unmarked.clear()
            self.wait += 1
            require(self.wait<=6, 'trainer target timeout')
            return 'CAPTURE'
        # A pulse on the previously confirmed "none" row may leave both
        # contrasts just below 28. This exception can only discard a pair.
        dim_pick=False
        if verb=='TRAINER_PICK_ROW' and state=='unknown' and self.previous is not None:
            small=image[1::3,1::3]
            upper,lower=(np.median(crop(small,b)) for b in LIST_BANDS)
            dim_pick=(26<=lower-upper<28 and 26<=trainer_row(image,self.step)[0]<28 and
                      all(trainer_match(small,self.refs[75],b,.98) for b in LIST_TEXT) and
                      all(readable(crop(image,b)) for b in LIST_AREAS))
        require(state==expected or dim_pick, f'{verb}: expected {expected}, got {state}')
        # Normalized text correlation can still recognize a fading PAUSE.
        # Match both native menu crops' contrast gate before counting either
        # frame. Only a known, expected page gets a bounded capture-only wait.
        if areas and areas!=HUD_AREAS:
            contrast,minimum=trainer_row(image,self.step)
            readable_menu=all(readable(crop(image,b)) for b in areas)
            if dim_pick or not readable_menu or contrast<minimum:
                # Only pre-submission. Neither observation may be reused.
                # A reversed highlight contradicts the recognized selection.
                self.previous = None
                require(contrast>=0, f'{verb}: opposite trainer row')
                self.fades += 1
                require(self.fades<=2, f'{verb}: unreadable trainer menu')
                print(json.dumps(dict(trainer_recapture=t.number,stage=verb,
                                      contrast=contrast,minimum=minimum,readable=bool(readable_menu))),
                      flush=True)
                return 'CAPTURE'
        if self.previous is None:
            self.previous = image
            return 'CAPTURE'
        if verb=='TRAINER_RESUME' and not stable_resume(self.previous,image):
            # The selection pulses even when the page and row stay fixed.
            # Check every adjacent pair, never skip an intervening image.
            # Both frames still need identification, contrast and readability.
            self.resume_changes += 1
            require(self.resume_changes<=4, 'unstable resume menu')
            self.previous = image
            return 'CAPTURE'
        if state in ('hud','target_candidate'):
            require(self.arrival.has_arrived(Image.fromarray(self.previous),Image.fromarray(image)),
                    'trainer HUD changed')
        if state=='target_candidate':
            roi = (927,522,66,84)
            require(trainer_match(image,self.previous,roi,.90), 'trainer moved')
        self.previous = None
        self.fades = 0
        self.step += 1
        if verb=='TRAINER_DONE':
            return 'START'
        return verb+' '+signature(image,areas)


def garage_command(step):
    return ' '.join([VERBS[step]]+[str(v) for r in boxes(step) for v in r])


class Route:
    """Only two fresh observations of the expected state can issue one step."""
    def __init__(self,refs,arrival,trainer=None):
        self.refs, self.arrival = refs, arrival
        self.trainer = Trainer(trainer,arrival) if trainer is not None else None
        self.previous = self.last = None
        self.step = self.wait = 0
        self.done = False

    def observe(self,t,image):
        follow = self.trainer and self.trainer.step
        require(not self.done and (follow or t.stage==STAGES[self.step]), 'unexpected stage')
        if self.last:
            require(t.number==self.last.number+1 and t.frame>self.last.frame and
                    1200<=t.tick-self.last.tick<=12000, 'stale or missing image')
        else:
            require(t.number==1, 'not a new inspection')
        self.last = t
        if follow:
            result = self.trainer.observe(t,image)
            self.done = result=='START'
            return result
        if self.step==6:
            require(self.wait<15, 'arrival timeout')
            self.wait += 1
            current = Image.fromarray(image)
            if self.arrival.is_ac_test_hud(current):
                if self.trainer:
                    return self.trainer.observe(t,image)
                if self.previous is not None:
                    require(self.arrival.has_arrived(self.previous,current), 'HUD pair disagrees')
                    self.done = True
                    return 'START'
                self.previous = current
            else:
                require(not self.trainer or self.trainer.previous is None, 'trainer HUD disappeared')
                require(self.previous is None, 'HUD disappeared')
                require(identify(image,self.refs) is None, 'unexpected return to menu')
            return 'CAPTURE'
        label = identify(image,self.refs)
        # The first few frames may show a black screen or the AC without UI.
        # Never retry a recognized menu, visible row or partial dialog. A
        # CAPTURE does not count toward the two fresh design observations.
        if (self.step==0 and t.stage=='OPERATION' and t.number<=4 and self.previous is None
                and not self.wait and label is None and all(crop(image,b).max()<160 for b in REGIONS[1:-1]+ROWS)
                and all(np.median(crop(image,b))<=70 for b in ROWS)
                and not any(readable(crop(image,b)) for b in CHOICES)
                and not any(matches(crop(image,b),r,.94) for b,r in zip(DIALOG,self.refs[4]))):
            if all(crop(image,REGIONS[k]).max()<160 for k in (0,5)):
                return 'CAPTURE'
            # On the very first frame the design title and description may
            # precede every menu row. Native CAPTURE settles for 1200 ms.
            # From here both following frames must be complete observations.
            if t.number==1 and all(matches(crop(image,REGIONS[k]),self.refs[0][k],.98) for k in (0,5)):
                self.wait=1
                return 'CAPTURE'
        if self.step and label==STATES[self.step-1] and self.previous is None and self.wait<2:
            self.wait += 1
            return 'CAPTURE'
        require(label==STATES[self.step], f'expected {STATES[self.step]}, got {label}')
        areas = [crop(image,b) for b in boxes(self.step)]
        require(all(readable(a) for a in areas), 'unreadable target')
        if self.previous is None:
            self.previous = [a.copy() for a in areas]
            return 'CAPTURE'
        require(all(matches(a,b,.94) for a,b in zip(areas,self.previous)), 'unstable target')
        command = garage_command(self.step)
        self.previous = None
        self.wait = 0
        self.step += 1
        return command


def replay(folder,refs):
    # No commands, synthetic re-timing, or implicit live mode. Old inspections
    # have only one image for some states and cannot prove two-frame stability.
    seen = []
    for n,path in enumerate(sorted(folder.glob('inspect-???.txt')),1):
        t = ticket(folder,n)
        label = identify(read_image(folder/(t.stem+'.ppm')),refs)
        require(label is not None and (t.stage==STAGES[STATES.index(label)] or (label=='no' and t.stage=='AC_TEST_CONFIRM')),f'unverified image {n}')
        if not seen or seen[-1]!=label:
            require(len(seen)<6 and label==STATES[len(seen)],f'wrong order at image {n}')
            seen.append(label)
    require(seen, 'no inspection images')
    return dict(mode='review',labels=seen,images=n,submitted=0)


def validate_run(folder,pid,log):
    require(0<pid<2**32 and re.fullmatch(rf'ac-test-\d{{8}}-\d{{6}}-{pid}',folder.name),
            'session name / PID mismatch')
    require(folder.absolute()==folder.resolve() and folder.parent.resolve()==ADDONS.resolve(),
            'unexpected session path')
    require(log.count('AC TEST directory created: ')==1 and
            'AC TEST directory created: '+folder.name+'\n' in log and
            'AC TEST OPERATION route,' in log, 'not the active OPERATION session')


def validate_session(folder,pid,log):
    validate_run(folder,pid,log)
    require(not any(x in log for x in ('Inspection closed','Inspection rejected','Inspection step refused')),
            'inspection stopped or previous request rejected')


# --background: AC6VR_BACKGROUND=1. AC6VRBoot keeps the game behind other
# windows and isolates physical input, so the game window stands in for the
# foreground and the user's own activity does not count as input.
BACKGROUND = False


def foreground_window():
    if BACKGROUND:
        u = ctypes.windll.user32
        u.FindWindowW.restype = ctypes.c_void_p
        hwnd = ctypes.c_void_p(u.FindWindowW(GAME_CLASS,None))
        require(hwnd.value, 'no game window')
        owner = ctypes.c_ulong()
        require(u.GetWindowThreadProcessId(hwnd,ctypes.byref(owner)), 'cannot verify game window owner')
        require(not u.IsIconic(hwnd), 'game window minimized')
        return hwnd.value,owner.value
    u = ctypes.windll.user32
    u.GetForegroundWindow.restype = ctypes.c_void_p
    hwnd = ctypes.c_void_p(u.GetForegroundWindow())
    require(hwnd.value, 'no foreground window visible to this process')
    owner = ctypes.c_ulong()
    require(u.GetWindowThreadProcessId(hwnd,ctypes.byref(owner)), 'cannot verify foreground window owner')
    require(not u.IsIconic(hwnd), 'foreground game window minimized')
    return hwnd.value,owner.value


def startup_window():
    # The foreground window can be null during an activation transition.
    try:
        return foreground_window()
    except ValueError:
        return None,0


class LastInputInfo(ctypes.Structure):
    _fields_ = [('cbSize',ctypes.c_uint32),('dwTime',ctypes.c_uint32)]


def input_idle():
    if BACKGROUND:
        return True
    # Only use the session's idle duration. Do not inspect or save any input.
    info = LastInputInfo(ctypes.sizeof(LastInputInfo),0)
    if not ctypes.windll.user32.GetLastInputInfo(ctypes.byref(info)):
        return False
    elapsed = (ctypes.windll.kernel32.GetTickCount()-info.dwTime) & 0xffffffff
    return 5000<=elapsed<0x80000000


def first_pending(folder):
    return not any((folder/name).exists() for name in ('inspect.stop','inspect-001.txt','inspect-001.ppm'))


def focus_allowed(folder,pid):
    # Boot may not be ready yet. Camera detection ends title confirms, not
    # the foreground requirement during the eight-second garage settle.
    if not first_pending(folder):
        return False
    try:
        boot = (ADDONS.parent/'boot.log').read_bytes()
        log = (ADDONS/'AC6VR.log').read_text(encoding='utf-8',errors='replace')
    except OSError:
        return False
    validate_session(folder,pid,log)
    return (b'Garage keyboard simulation ready' in boot and
            b'garage test timeout' not in boot and
            (b'garage test confirms stopped' not in boot or 'Core garage camera detected' in log))


def game_window(pid):
    u = ctypes.windll.user32
    u.FindWindowW.restype = ctypes.c_void_p
    hwnd = ctypes.c_void_p(u.FindWindowW(GAME_CLASS,None))
    if not hwnd.value:
        return None
    owner = ctypes.c_ulong()
    require(u.GetWindowThreadProcessId(hwnd,ctypes.byref(owner)) and owner.value==pid,
            'game window PID mismatch')
    return hwnd.value


def startup_focus(pid,start,guard,pending,*,end=None,identity=None,allowed=lambda:True):
    """One foreground budget shared by the title and first capture wait."""
    u = ctypes.windll.user32
    end = start+45 if end is None else end
    def target():
        hwnd = ctypes.c_void_p(game_window(pid))
        if not hwnd.value:
            return None
        if identity and hwnd.value!=identity.hwnd:
            return None
        if u.IsWindowVisible(hwnd) and not u.IsIconic(hwnd) and u.IsWindowEnabled(hwnd):
            return hwnd.value
        return None

    checks = active = requests = 0
    while time.monotonic()<end:
        guard()
        if not pending():
            break
        if time.monotonic()<start+22:
            time.sleep(.25)
            continue
        current = startup_window()
        checks += 1
        if current[1]==pid:
            active += int(not identity or current[0]==identity.hwnd)
        elif not requests and current[0] and input_idle() and allowed():
            hwnd = target()
            if hwnd:
                if time.monotonic()+.6>=end:
                    break
                time.sleep(.6)
                guard()
                born = check_game(pid)
                require(not identity or born==identity.born,'game process changed')
                if (pending() and allowed() and target()==hwnd and startup_window()==current and
                        input_idle() and pending() and time.monotonic()<end):
                    requests += 1
                    u.SetForegroundWindow(ctypes.c_void_p(hwnd))
        time.sleep(.25)
    return dict(title_checks=checks,title_active=active,focus_requests=requests)


@contextmanager
def game_handle(pid,access=0):
    k = ctypes.windll.kernel32
    k.OpenProcess.restype = ctypes.c_void_p
    handle = ctypes.c_void_p(k.OpenProcess(0x1000|access,False,pid))
    require(handle.value, 'game PID unavailable')
    try:
        path = ctypes.create_unicode_buffer(32768)
        size = ctypes.c_ulong(len(path))
        require(k.QueryFullProcessImageNameW(handle,0,path,ctypes.byref(size)) and
                Path(path.value).resolve()==(ROOT.parent/'Game'/'armoredcore6.exe').resolve(),
                'wrong executable')
        times = [ctypes.c_uint64() for _ in range(4)]
        require(k.GetProcessTimes(handle,*(ctypes.byref(t) for t in times)) and times[0].value,
                'game creation time unavailable')
        yield handle,times[0].value
    finally:
        k.CloseHandle(handle)


def check_game(pid):
    with game_handle(pid) as (_,born):
        return born


def foreground(pid):
    # Read-only checks. The game also rechecks its window and current pixels.
    require(foreground_window()[1]==pid, 'foreground window belongs to another process')
    check_game(pid)
    return clock_ms()


def clock_ms():
    k = ctypes.windll.kernel32
    k.GetTickCount64.restype = ctypes.c_ulonglong
    return k.GetTickCount64()


class Submissions(dict):
    """One native pre-commit refusal may be retried by the owning launch."""
    rejected=None
    discarded=None

    def trainer_recheck(self,run,route,t,log):
        old=route.last
        menu=route.trainer
        if self.discarded is None and old and t.stage==old.stage and self and menu:
            step=menu.step-1
            if (2<=step<len(TRAINER)-1 and TRAINER[step][0]==old.stage and
                    next(reversed(self))==old.request+'.used'):
                frame,cmd=self[old.request+'.used']
                require(run and frame==old.frame and re.fullmatch(old.stage+r' [0-9a-f]{16}',cmd) and
                        t.number==old.number+1 and old.number<=77 and menu.previous is None and
                        not route.done,'invalid trainer recheck')
                self.discarded=old,t,step,cmd
                self.prove_discard(run.folder,log())
                menu.step=step
                print(json.dumps(dict(trainer_discarded=old.number,stage=t.stage)),flush=True)
        if self.discarded:
            old,first,step,_=self.discarded
            if t.number in (first.number,first.number+1):
                require(menu and menu.step==step and t.stage==first.stage and
                        (menu.previous is None)==(t==first),'interrupted trainer recheck')
                return True
        return False

    def prove_discard(self,folder,log):
        old,first,step,cmd=self.discarded
        used=folder/(old.request+'.used')
        require(ticket(folder,old.number,True)==old and ticket(folder,first.number,True)==first and
                not used.is_symlink() and used.read_bytes()==cmd.encode('ascii'),'discarded request changed')
        owner=re.search(r'\[\s*(\d+)\].*AC TEST directory created:',log)
        require(owner and log.count('Inspection trainer discarded')==1 and
                'Inspection trainer stopped' not in log and 'Inspection trainer fence failed' not in log,
                'ambiguous trainer discard')
        prefix=r'\[\s*'+owner[1]+r'\]\s*\|\s*'
        lines=[s for s in log.splitlines() if 'Inspection ' in s or 'AC TEST recording accepted' in s]
        i=next(i for i,s in enumerate(lines) if 'Inspection trainer discarded' in s)
        def ready(x):
            return prefix+rf'INFO\s*\|\s*Inspection {x.number} ready frame={x.frame} stage=3$'
        match=re.search(prefix+rf'WARN\s*\|\s*Inspection trainer discarded image={old.number} frame={old.frame} '
                        rf'step={step} reason=verify-timeout queuedMs=(\d+) verifyMs=(\d+)$',lines[i])
        require(0<i<len(lines)-1 and all(log.count(f'Inspection {x.number} ready ')==1 for x in (old,first)) and
                re.search(ready(old),lines[i-1]) and
                re.search(ready(first),lines[i+1]) and match and 250<=int(match[2])<2000 and
                int(match[1])+int(match[2])<5000 and
                not re.search(rf'Inspection accepted one step on frame {old.frame}\b',log),
                'unverified trainer discard')

    def reconcile(self,run,route,t,log):
        if self.rejected is None and 'Inspection rejected' in log:
            old=route.last
            step=route.step-1
            require(run and old and 0<=step<len(VERBS) and not route.done and
                    not (route.trainer and route.trainer.step) and
                    old.stage==t.stage==STAGES[step] and old.number+1==t.number and
                    self and next(reversed(self))==old.request+'.used' and
                    self[old.request+'.used']==(old.frame,garage_command(step)),
                    'not a retryable garage step')
            self.rejected=old,t,step
            self.prove(run.folder,log)
            route.step=step
            route.previous=None
            route.wait=0
            print(json.dumps(dict(rejected_frame=old.frame,recheck_from=t.number)),flush=True)
        if self.rechecking(t):
            _,first,step=self.rejected
            require(route.step==step and t.stage==first.stage and
                    (route.previous is None)==(t==first),'interrupted garage recheck')
            return True
        return False

    def rechecking(self,t):
        return self.rejected and t.number in (self.rejected[1].number,self.rejected[1].number+1)

    def prove(self,folder,log):
        # A .used file alone predates verification. In Phase::Verify only
        # the branch opposite review.commit/send emits this exact warning.
        old,first,step=self.rejected
        require(ticket(folder,old.number)==old and ticket(folder,first.number)==first,
                'garage recheck ticket changed')
        used=folder/(old.request+'.used')
        require(not used.is_symlink() and used.read_bytes()==garage_command(step).encode('ascii'),
                'rejected request changed')
        owner=re.search(r'\[\s*(\d+)\].*AC TEST directory created:',log)
        refusal=f'Inspection rejected stale or changed game image {old.frame}'
        require(owner and log.count('Inspection rejected')==1,'ambiguous inspection refusal')
        prefix=r'\[\s*'+owner[1]+r'\]\s*\|\s*'
        def ready(x):
            return f'Inspection {x.number} ready frame={x.frame} stage={step//2}'
        lines=[line for line in log.splitlines() if 'Inspection ' in line or
               'AC TEST OPERATION reviewed step' in line or 'AC TEST recording accepted' in line]
        matches=[i for i,line in enumerate(lines) if 'Inspection rejected' in line]
        i=matches[0]
        require(0<i<len(lines)-1 and
                all(re.search(prefix+level+r'\s*\|\s*'+message+r'$',line)
                    for line,level,message in zip(lines[i-1:i+2],('INFO','WARN','INFO'),
                                                  (ready(old),refusal,ready(first)))) and
                log.count(ready(old)+'\n')==log.count(ready(first)+'\n')==1 and
                f'AC TEST OPERATION reviewed step on image {old.number},' not in log,
                'unverified garage refusal')
        return log.replace(refusal,'',1)


def check_ready(folder,pid,t,log,now,submitted,trainer=False):
    discarded=getattr(submitted,'discarded',None)
    if discarded:
        submitted.prove_discard(folder,log)
    rejected=getattr(submitted,'rejected',None)
    if rejected:
        log=submitted.prove(folder,log)
    validate_session(folder,pid,log)
    require(0<=now-t.tick<5000 and t==ticket(folder,t.number,trainer), 'expired or replaced ticket')
    require(not (folder/'inspect.stop').exists() and not any(folder.glob('ac-test.start*'))
            and not any(folder.glob('*.req')), 'stop or competing request')
    require({f.name for f in folder.glob('*.req.used')}==set(submitted),'unknown request history')
    require(not any(folder.glob(f'inspect-{t.number+1:03}.*')), 'not the latest image')
    stages = {'OPERATION':0,'AC_TEST':1,'AC_TEST_SELECT_YES':2,'AC_TEST_CONFIRM':2,'LOCKED':3}
    if trainer:
        stages.update({v:3 for v,_,_ in TRAINER[1:]})
    require(t.stage in stages,'unexpected ticket stage')
    stage = stages[t.stage]
    require(f'Inspection {t.number} ready frame={t.frame} stage={stage}\n' in log,'unverified inspection')
    accepted = re.findall(r'Inspection accepted one step on frame (\d+) stage=\d+',log)
    require(accepted==[str(frame) for frame,cmd in submitted.values()
                       if cmd!='CAPTURE' and (not rejected or frame!=rejected[0].frame)
                       and (not discarded or frame!=discarded[0].frame)],
            'step not acknowledged on the expected frame')
    if submitted:
        used,(_,cmd) = next(reversed(submitted.items()))
        require((folder/used).read_bytes()==cmd.encode('ascii'), 'request changed')


def check_submission(folder,pid,t,cmd,route,log,submitted,expanded,guard,deadline,identity,focus_end):
    # Before TRAINER_HUD, native Await accepts CAPTURE even if focus loss
    # marked the pixels stale. Settle needs foreground to take a fresh image.
    # Never wait out a focus loss for a keystroke, START or trainer action.
    retry = (identity is not None and route.trainer is not None and not expanded and
             route.trainer.step==0 and route.step==6 and t==route.last and
             t.stage=='LOCKED' and cmd=='CAPTURE')
    while True:
        guard()
        require(time.monotonic()<deadline,'session timeout')
        discarded=getattr(submitted,'discarded',None)
        if ((getattr(submitted,'rejected',None) and submitted.rechecking(t)) or
                (discarded and t.number in (discarded[1].number,discarded[1].number+1))):
            require(identity and (identity.folder,identity.pid)==(folder,pid),'recheck session changed')
            identity.validate_lock()
            require(check_game(pid)==identity.born and game_window(pid)==identity.hwnd and
                    startup_window()==(identity.hwnd,pid) and input_idle(),'garage recheck interrupted')
        if not retry:
            check_ready(folder,pid,t,log(),foreground(pid),submitted,expanded)
            return
        require(time.monotonic()<focus_end,'capture foreground timeout')
        require((identity.folder,identity.pid)==(folder,pid),'capture session changed')
        identity.validate_lock()
        require(check_game(pid)==identity.born and game_window(pid)==identity.hwnd,
                'capture process or window changed')
        check_ready(folder,pid,t,log(),clock_ms(),submitted,False)
        if startup_window()==(identity.hwnd,pid):
            require(time.monotonic()<focus_end and 0<=clock_ms()-t.tick<5000,
                    'expired capture ticket')
            return
        # Keep only the request address. Discard both pre-loss observations
        # so the next approval must come from two new consecutive HUD images.
        route.previous = route.trainer.previous = None
        time.sleep(min(.05,max(0,focus_end-time.monotonic())))


class GarageFocus:
    """One recovery shared by all six garage steps, only in native Settle."""
    def __init__(self,run):
        self.run=run
        self.used=False
        self.reset()

    def reset(self):
        self.since=None
        self.checks=0
        self.lost=False

    def report(self,t):
        if self.checks:
            print(json.dumps(dict(garage_wait_after=t.number,foreground_checks=self.checks,
                                  foreground_lost=self.lost,garage_focus_used=self.used)),flush=True)
        self.reset()

    def observe(self,route,submitted,log,guard,end):
        t=route.last
        if not t or not submitted or next(reversed(submitted))!=t.request+'.used':
            return
        frame,cmd=submitted[t.request+'.used']
        step=route.step-int(cmd!='CAPTURE')
        if (not 0<=step<len(VERBS) or t.stage!=STAGES[step] or t.frame!=frame
                or cmd not in ('CAPTURE',garage_command(step))):
            return
        run=self.run
        folder=run.folder
        # Native moves a key request to .used BEFORE verification. Only
        # the matching post-commit log starts the stable wait for that step.
        ack=f'Inspection accepted one step on frame {frame} stage={route.step//2}\n'
        if not (folder/(t.request+'.used')).is_file() or (cmd!='CAPTURE' and ack not in log()):
            self.since=None
            return
        current=startup_window()
        now=time.monotonic()
        self.checks+=1
        if current!=(run.hwnd,run.pid):
            self.lost=True
            route.previous=None  # Also discard for a spontaneous return.
        if self.used or not current[0] or current[1]==run.pid or not input_idle():
            self.since=None
            return
        key=(t,current)
        if not self.since or self.since[0]!=key:
            self.since=(key,now)
            return
        if now-self.since[1]<.6 or not 1600<=clock_ms()-t.tick<5000:
            return
        guard()
        run.validate_lock()
        require(check_game(run.pid)==run.born and game_window(run.pid)==run.hwnd,
                'garage window changed')
        u=ctypes.windll.user32
        hwnd=ctypes.c_void_p(run.hwnd)
        if (not u.IsWindowVisible(hwnd) or u.IsIconic(hwnd) or not u.IsWindowEnabled(hwnd)
                or any(folder.glob(f'inspect-{t.number+1:03}.*'))):
            return
        latest=log()
        check_ready(folder,run.pid,t,latest,clock_ms(),submitted)
        if cmd!='CAPTURE' and ack not in latest:
            return
        if (startup_window()!=current or not input_idle() or time.monotonic()>=end or
                (folder/'inspect.stop').exists() or any(folder.glob('*.req')) or
                any(folder.glob('ac-test.start*')) or any(folder.glob(f'inspect-{t.number+1:03}.*'))):
            self.since=None
            return
        self.used=True
        ok=u.SetForegroundWindow(hwnd)
        print(json.dumps(dict(garage_focus_requests=1,accepted=bool(ok))),flush=True)


def await_capture(base,number,end,guard,log,trainer,watch=None):
    # The native writer creates .txt before writing and closing it. Only
    # the ready log is published after close. Preserve the tighter RESUME
    # budget and the original capture deadline for every other observation.
    resume = (trainer is not None and trainer.previous is not None and
              trainer.step<len(TRAINER) and TRAINER[trainer.step][0]=='TRAINER_RESUME')
    path = base.with_suffix('.txt')
    while not path.exists():
        guard()
        require(time.monotonic()<end and not (base.parent/'inspect.stop').exists(),
                'inspection stopped or timed out')
        if watch:
            watch(end)
        time.sleep(.015 if resume else .10)
    limit = min(end,time.monotonic()+(.05 if resume else 1.5))
    ready = f'Inspection {number} ready frame='
    while True:
        guard()
        require(time.monotonic()<end and not (base.parent/'inspect.stop').exists(),
                'inspection stopped or timed out')
        if ready in log():
            return  # ticket() and check_ready() still verify exact stage/frame/history twice
        require(time.monotonic()<limit,'missing resume ready log' if resume else 'missing inspection ready log')
        time.sleep(.005 if resume else .025)


def live(folder,refs,pid,arrival,guard=lambda: None,trainer=None,launched=None,identity=None):
    require(os.name=='nt', 'Windows only')
    def log():
        return (ADDONS/'AC6VR.log').read_text(encoding='utf-8',errors='replace')
    validate_session(folder,pid,log())
    require(not any(folder.glob('*.req*')) and not any(folder.glob('ac-test.start*')),
            'already in progress')
    if launched is None:
        with (folder/'auto-ac-test.lock').open('x',encoding='ascii') as fp:
            fp.write(str(pid))
    else:
        require(identity and identity.pid==pid and identity.folder==folder,'unbound launch')
        identity.validate_lock()
    route = Route(refs,arrival,trainer)
    submitted = Submissions()
    recovery = GarageFocus(identity) if launched is not None else None
    deadline = time.monotonic()+(170 if trainer else 135)
    first_end = min(deadline,time.monotonic()+90)
    if launched is not None:
        # Overlap monitoring with the original wait, never append another 90 s.
        first_end = min(deadline,max(launched+45,time.monotonic())+90,launched+245)
        counters = startup_focus(pid,launched,guard,lambda:first_pending(folder),
                                 end=first_end,identity=identity,
                                 allowed=lambda:focus_allowed(folder,pid))
        print(json.dumps(counters),flush=True)
    for number in range(1,81 if trainer else 41):
        base = folder/f'inspect-{number:03}'
        end = first_end if number==1 else min(deadline,time.monotonic()+10)
        watch = (lambda until:recovery.observe(route,submitted,log,guard,until)) if recovery else None
        try:
            await_capture(base,number,end,guard,log,route.trainer,watch)
        finally:
            if recovery:
                recovery.report(route.last)
        expanded = bool(route.trainer and route.trainer.step)
        t = ticket(folder,number,expanded)
        image = read_image(base.with_suffix('.ppm'))
        recheck=(not expanded and t.stage in STAGES[:6] and
                 submitted.reconcile(identity if launched is not None else None,route,t,log()))
        if recheck:
            require(identify(image,refs)==STATES[route.step],'garage recheck state changed')
        retry_menu=expanded and submitted.trainer_recheck(identity if launched is not None else None,route,t,log)
        cmd = route.observe(t,image)
        if retry_menu:
            _,first,step,_=submitted.discarded
            require((t==first and cmd=='CAPTURE' and route.trainer.previous is not None) or
                    (t!=first and cmd.startswith(TRAINER[step][0]+' ')),'trainer recheck needs a new pair')
        # A trainer can still be landing after three rapid captures (34296).
        # Delay the first resample only. Publication rechecks the original
        # ticket, process, focus and deadline. Never sleep on an input.
        if (cmd=='CAPTURE' and t.stage=='TRAINER_DONE' and route.trainer and
                route.trainer.flash==number):
            guard()
            time.sleep(min(.65,max(0.,deadline-time.monotonic())))
            guard()
        if recheck:
            _,first,step=submitted.rejected
            require(cmd==('CAPTURE' if first==t else garage_command(step)),'invalid garage recheck')
        require(cmd=='START' or number<(80 if expanded else 40),'capture limit')
        target = folder/('ac-test.start' if cmd=='START' else t.request)
        body = str(t.tick) if cmd=='START' else cmd
        tmp = folder/f'.auto-ac-test-{number:03}.pending'
        # One short wait budget across staging and publication. The five-second
        # ticket lifetime and the original route deadline remain authoritative.
        focus_end = min(deadline,time.monotonic()+1.5)
        def validate():
            check_submission(folder,pid,t,cmd,route,log,submitted,expanded,guard,deadline,
                             identity if launched is not None else None,focus_end)
        validate()
        pending = tmp.open('xb')
        try:
            with pending:
                pending.write(body.encode('ascii'))
            validate()
            if cmd=='CAPTURE':
                require(not tmp.is_symlink() and tmp.read_bytes()==b'CAPTURE',
                        'capture request changed before publication')
            # On Windows rename never replaces an existing destination.
            tmp.rename(target)
        except BaseException:
            tmp.unlink(missing_ok=True)
            raise
        print(json.dumps(dict(image=number,stage=t.stage,action=cmd.split()[0])),flush=True)
        if cmd=='START':
            ack = f'AC TEST recording accepted on image {number} frame {t.frame}\n'
            until = time.monotonic()+5
            while time.monotonic()<until:
                guard()
                current = log()
                if ack in current and ('AC TEST directory created: '+folder.name+'\n') in current:
                    return dict(result='accepted',image=number)
                time.sleep(.10)
            raise ValueError('start not acknowledged')
        submitted[target.name+'.used'] = (t.frame,cmd)
    raise ValueError('capture limit')


def file_hash(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream,'sha256').digest()


def snapshot(config,check_dedicated=True):
    profiles = [p for p in config.parent.iterdir() if p.is_dir() and p.name.isdecimal()]
    require(len(profiles)==1 and (not check_dedicated or (profiles[0]/'AC60000.ac6vr').stat().st_size>=1024),
            'dedicated save missing or ambiguous')
    require(not any(config.parent.glob(config.name+'.ac6vr-original*')), 'previous restore pending')
    return {p.name:file_hash(p) for p in (config,*profiles[0].glob('AC60000.sl2*'))}


def dedicated_snapshot(config):
    # VR saves can legitimately change. Verify both files and record changes,
    # never write their contents, profile name or digest to the route folder.
    profiles=[p for p in config.parent.iterdir() if p.name.isdecimal() and p.is_dir()]
    require(len(profiles)==1 and profiles[0].absolute()==profiles[0].resolve(),
            'unexpected dedicated profile')
    result={}
    for name,minimum in (('AC60000.ac6vr',1024),('AC60000.ac6vr.bak',1)):
        path=profiles[0]/name
        require(path.absolute()==path.resolve() and path.is_file() and path.stat().st_size>=minimum,
                'missing or undersized '+name)
        result[name]=(path.stat().st_size,file_hash(path))
    return profiles[0].name,result


def validate_diagnostics(env, *, trainer=False):
    """Mirror native OPERATION options before touching saves, desktop or launcher."""
    def option(key):
        return env.get('AC6VR_'+key, '')

    def enabled(key):
        value = option(key)
        require(value in ('', '0', '1'), f'AC6VR_{key} must be 1, 0 or unset')
        return value == '1'

    def needs(key, condition, detail):
        require(condition, f'AC6VR_{key}=1 requires {detail}')

    mode = option('HUD_DELTA')
    require(mode in ('', '0', '1', '2', '3', '4', '5'), 'AC6VR_HUD_DELTA must be 0..5 or unset')
    static, moving = enabled('TEST_STATIC_SEAT'), enabled('TEST_MOVING_SEAT')
    timer = option('TEST_SEAT_HUD_MS')
    if enabled('TEST_NATIVE_STRAFE'):
        # Native comparison observes the moving trial but never applies its camera.
        # The DLL checks string length, so even an explicit '0' can conflict.
        for key in ('TEST_STATIC_SEAT', 'TEST_MOUNT_SEAT', 'TEST_SEAT_HUD_TURN'):
            needs('TEST_NATIVE_STRAFE', not option(key), 'AC6VR_'+key+' unset')
        needs('TEST_NATIVE_STRAFE', moving and trainer, 'AC6VR_TEST_MOVING_SEAT=1 and --trainer-reference')
        needs('TEST_NATIVE_STRAFE', option('TEST_STRAFE_AD') in ('LEFT_RIGHT_ONLY', 'PROBE_DEFAULT'),
              'AC6VR_TEST_STRAFE_AD=LEFT_RIGHT_ONLY or PROBE_DEFAULT')
        needs('TEST_NATIVE_STRAFE', mode == '2' and timer == '5900',
              'AC6VR_HUD_DELTA=2 and AC6VR_TEST_SEAT_HUD_MS=5900')
    # SeatHudCapture::setup selects the turn branch first. An invalid turn
    # closes capture entirely, so do not silently retry without this flag.
    if enabled('TEST_SEAT_HUD_TURN'):
        needs('TEST_SEAT_HUD_TURN', mode == '2' and moving and not timer,
              'AC6VR_HUD_DELTA=2 (group), AC6VR_TEST_MOVING_SEAT=1 and AC6VR_TEST_SEAT_HUD_MS unset. '
              'For distance capture use AC6VR_HUD_DELTA=3 without AC6VR_TEST_SEAT_HUD_TURN')
    if timer:
        require(re.fullmatch('[0-9]{4}', timer) and 4000 <= int(timer) <= 8899,
                'AC6VR_TEST_SEAT_HUD_MS must be 4000..8899 or unset')
        require((static or moving) and mode in ('2', '3', '4', '5'),
                'AC6VR_TEST_SEAT_HUD_MS requires AC6VR_TEST_STATIC_SEAT=1 or AC6VR_TEST_MOVING_SEAT=1, '
                'and AC6VR_HUD_DELTA=2, 3, 4 or 5')

    # Native moving/mount checks use GetEnvironmentVariableW length here.
    # A present literal "0" still blocks the corresponding trial.
    if moving:
        needs('TEST_MOVING_SEAT', not option('TEST_STATIC_SEAT'), 'AC6VR_TEST_STATIC_SEAT unset')
    strafe = option('TEST_STRAFE_AD')
    if strafe and strafe != '0':
        require(strafe in ('LEFT_RIGHT_ONLY', 'PROBE_DEFAULT'),
                'AC6VR_TEST_STRAFE_AD must be LEFT_RIGHT_ONLY or PROBE_DEFAULT')
        require(moving and trainer, 'AC6VR_TEST_STRAFE_AD requires AC6VR_TEST_MOVING_SEAT=1 '
                'and --trainer-reference for the completed trainer sequence')
    mount = enabled('TEST_MOUNT_SEAT')
    if mount:
        for key in ('TEST_STATIC_SEAT', 'TEST_MOVING_SEAT', 'TEST_STRAFE_AD', 'TEST_SEAT_HUD_MS'):
            needs('TEST_MOUNT_SEAT', not option(key), 'AC6VR_'+key+' unset')
    if 'AC6VR_TEST_MOUNT_HEIGHT_MM' in env:
        require(mount and option('TEST_MOUNT_HEIGHT_MM') in ('9100', '9150', '9300', '9375', '9424'),
                'AC6VR_TEST_MOUNT_HEIGHT_MM requires AC6VR_TEST_MOUNT_SEAT=1 and '
                'one of 9100, 9150, 9300, 9375, 9424')

    # Gauge modes already enable the white probe internally.
    white = enabled('HUD_DISTANCE_WHITE')
    if white:
        needs('HUD_DISTANCE_WHITE', mode in ('3', '4', '5'), 'AC6VR_HUD_DELTA=3 for distance or 4/5 for gauges')
    if enabled('HUD_DISTANCE_112'):
        needs('HUD_DISTANCE_112', mode == '3' and white,
              'AC6VR_HUD_DELTA=3 and AC6VR_HUD_DISTANCE_WHITE=1')
    if enabled('HUD_GAUGE_PIXELS'):
        needs('HUD_GAUGE_PIXELS', mode == '4', 'AC6VR_HUD_DELTA=4')
    stages = enabled('HUD_GAUGE_STAGES')
    if stages:
        needs('HUD_GAUGE_STAGES', mode == '5', 'AC6VR_HUD_DELTA=5')
    if enabled('HUD_GAUGE_JOINT'):
        needs('HUD_GAUGE_JOINT', stages and mode == '5',
              'AC6VR_HUD_DELTA=5 and AC6VR_HUD_GAUGE_STAGES=1')
    passes, shapes = enabled('TEST_CORE_PASSES'), enabled('TEST_PART_SHAPES')
    if enabled('TEST_HIDE_CORE'):
        needs('TEST_HIDE_CORE', passes and (static or moving) and not enabled('TEST_NATIVE_STRAFE'),
              'AC6VR_TEST_CORE_PASSES=1 and a static or moving seat with camera writes')
    if shapes:
        needs('TEST_PART_SHAPES', passes, 'AC6VR_TEST_CORE_PASSES=1')
    if enabled('TEST_PART_LAG'):
        needs('TEST_PART_LAG', moving and shapes, 'AC6VR_TEST_MOVING_SEAT=1 and AC6VR_TEST_PART_SHAPES=1')


def preflight(config):
    require(os.name=='nt' and sys.flags.isolated and sys.flags.dont_write_bytecode,
            'use the bundled Windows Python with -I -B')
    addon = ADDONS/'AC6VR.addon64'
    # The last finished deployment. build/Release may already hold the next version.
    record = ROOT/'build/installed.json'
    installed = json.loads(record.read_text(encoding='utf-8'))['files'] if record.exists() else {}
    for path in (addon,ROOT/'AC6VR.exe',ROOT/'offline/AC6VRBoot.dll'):
        require(file_hash(path)==(bytes.fromhex(installed[path.name]) if path.name in installed
                                  else file_hash(ROOT/'build/Release'/path.name)),
                'deployment mismatch: '+path.name)
    data = addon.read_bytes()
    require(all(x in data for x in (b'AC_TEST_SELECT_YES',b'AC TEST OPERATION combat window')),
            'operation mode not deployed')
    if os.environ.get('AC6VR_TEST_NATIVE_STRAFE') == '1':
        require(b'AC TEST native strafe observe-only armMs=5900 cameraWrite=0' in data,
                'AC6VR_TEST_NATIVE_STRAFE requested but native comparison not deployed')
    probe = subprocess.run(['powershell.exe','-NoProfile','-NonInteractive','-Command',
        'if(Get-Process AC6VR,armoredcore6,me3 -ErrorAction SilentlyContinue){exit 1};exit 0'],
        creationflags=subprocess.CREATE_NO_WINDOW,timeout=10)
    require(probe.returncode==0,'launcher, game or loader already active')
    return snapshot(config)


DESKTOP_SIDES = ('claude','codex')


def desktop_side(environ=None):
    """Lease owner for desktop_turn.py. Claude Code operates this project by default.

    AC6VR_DESKTOP_SIDE=claude|codex overrides. Without it, a Codex shell
    (CODEX_THREAD_ID only) keeps its own name so it never takes Claude's lease.
    """
    environ = os.environ if environ is None else environ
    side = environ.get('AC6VR_DESKTOP_SIDE')
    if side is None:
        codex = environ.get('CODEX_THREAD_ID') and not environ.get('CLAUDE_CODE_SESSION_ID')
        side = 'codex' if codex else 'claude'
    require(side in DESKTOP_SIDES,'AC6VR_DESKTOP_SIDE must be claude or codex')
    return side


class DesktopTurn:
    """Own one shared turn. A failed or late renewal never resumes the route."""
    def __init__(self,helper,side=None):
        self.helper = helper
        self.side = desktop_side() if side is None else side
        require(self.side in DESKTOP_SIDES,'unknown desktop side')
        self.acquired = None
        self.failed = False

    def call(self,verb):
        result = subprocess.run([sys.executable,'-I','-S',self.helper,self.side,verb],
            capture_output=True, text=True, timeout=20, creationflags=subprocess.CREATE_NO_WINDOW)
        require(result.returncode==0 and
                (verb=='release' or result.stdout.startswith('READY: '+self.side+' ')),
                'desktop turn unavailable: '+verb)

    def guard(self):
        now = time.monotonic()
        require(not self.failed,'desktop turn lost')
        if self.acquired is not None and now-self.acquired<50:
            return
        self.failed = True
        require(self.acquired is None or now-self.acquired<90, 'desktop renewal missed')
        self.call('take')
        self.acquired = now
        self.failed = False

    def release(self):
        if self.acquired is not None:
            self.call('release')
            self.acquired = None


def backup_generation(config):
    # -I intentionally excludes the script directory from module lookup.
    path = Path(__file__).resolve().with_name('ac6_save_backup.py')
    spec = importlib.util.spec_from_file_location('_ac6_run_backup',path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    try:
        spec.loader.exec_module(module)
        generation = module.backup_before_launch(config)
        require(isinstance(generation,Path) and generation.is_dir() and
                re.fullmatch(r'\d{8}-\d{6}-\d{6}',generation.name),'backup verification failed')
        return generation.name
    except Exception as e:
        raise ValueError('save backup failed: '+type(e).__name__) from None
    finally:
        sys.modules.pop(spec.name,None)


@dataclass(frozen=True)
class Operation:
    folder: Path
    pid: int
    born: int
    hwnd: int
    directory_id: int
    lock_id: int

    def validate_lock(self):
        folder = self.folder
        require(folder.stat().st_ino==self.directory_id and folder.absolute()==folder.resolve() and
                folder.parent.resolve()==ADDONS.resolve(),
                'recording directory changed')
        lock = folder/'auto-ac-test.lock'
        require(not lock.is_symlink() and lock.stat().st_ino==self.lock_id and
                lock.read_bytes()==str(self.pid).encode('ascii'),'dedicated lock changed')

    def stopped_log(self):
        self.validate_lock()
        log = (ADDONS/'AC6VR.log').read_text(encoding='utf-8',errors='replace')
        validate_run(self.folder,self.pid,log)
        stop = self.folder/'inspect.stop'
        require(not stop.is_symlink() and stop.is_file() and stop.stat().st_size==0,
                'dedicated stop missing')
        return log


def new_operation(before,earliest):
    # Only a newly created, unambiguous run confirmed by this game's own log.
    fresh = set(ADDONS.glob('ac-test-*'))-before
    if not fresh or not (ADDONS/'AC6VR.log').is_file():
        return None
    require(len(fresh)==1,'ambiguous recording')
    folder, = fresh
    log = (ADDONS/'AC6VR.log').read_text(encoding='utf-8',errors='replace')
    if 'AC TEST OPERATION route,' not in log or 'AC TEST directory created: '+folder.name+'\n' not in log:
        return None
    pid = int(folder.name.rsplit('-',1)[-1])
    validate_session(folder,pid,log)
    born = check_game(pid)
    info = folder.stat()
    created = getattr(info,'st_birthtime_ns',info.st_ctime_ns)//100+FILETIME_EPOCH
    require(earliest<=born<=created,'game creation time outside launch window')
    hwnd = game_window(pid)
    if not hwnd:
        return None
    lock = folder/'auto-ac-test.lock'
    with lock.open('x',encoding='ascii') as fp:
        fp.write(str(pid))
    return Operation(folder,pid,born,hwnd,info.st_ino,lock.stat().st_ino)


def stop_launched_game(run,launcher,end):
    # Obtain and check the actual process object again. Never terminate by
    # name, window, process tree or a second open of the numeric PID.
    k = ctypes.windll.kernel32
    with game_handle(run.pid,0x100001) as (handle,born):  # SYNCHRONIZE | TERMINATE
        require(born==run.born,'game process changed')
        run.stopped_log()
        if launcher.poll() is not None or time.monotonic()>=end:
            return
        status = k.WaitForSingleObject(handle,0)
        if status==0:
            return
        require(status==258,'game status unavailable')
        require(k.TerminateProcess(handle,1),'dedicated game termination failed')
        remaining = max(0,min(5000,int((end-time.monotonic())*1000)))
        require(k.WaitForSingleObject(handle,remaining)==0,'dedicated game did not exit')
        print(json.dumps(dict(cleanup='dedicated_game_exit_confirmed',pid=run.pid)),flush=True)


def wait_for_launcher(run,launcher,turn):
    """Keep the existing 50 s cleanup budget, including the launcher restore."""
    start = time.monotonic()
    end = start+50
    recovering = False
    if run:
        run.validate_lock()
        stop = run.folder/'inspect.stop'
        if not stop.exists():
            stop.touch(exist_ok=False)
            recovering = True
    minimized = shown = closed = None
    forced = False
    while launcher.poll() is None:
        require(time.monotonic()<end,'launcher still running; check before next run')
        if not turn.failed:
            try:
                turn.guard()
            except (OSError,ValueError,subprocess.TimeoutExpired):
                # A failed renewal must not lead to a window operation, even
                # if the game takes a while to respond to the stop file.
                recovering = False
        now = time.monotonic()
        if (recovering and not turn.failed and turn.acquired is not None and not forced and
                now-start>=3 and now<end):
            try:
                log = run.stopped_log()
                if closed is None and re.search(r'Inspection closed after \d+ images\b',log):
                    require(check_game(run.pid)==run.born and game_window(run.pid)==run.hwnd,
                            'game window changed')
                    u = ctypes.windll.user32
                    hwnd = ctypes.c_void_p(run.hwnd)
                    if launcher.poll() is None and time.monotonic()<end:
                        if shown is None:
                            if not u.IsIconic(hwnd):
                                minimized = None
                            elif minimized is None:
                                minimized = now
                            elif now-minimized>=1:
                                shown = now
                                ok = u.ShowWindowAsync(hwnd,4)  # SW_SHOWNOACTIVATE
                                if not ok:
                                    closed = now
                                print(json.dumps(dict(recovery='show_no_activate',queued=bool(ok))),flush=True)
                        elif u.IsWindowVisible(hwnd) and not u.IsIconic(hwnd) and u.IsWindowEnabled(hwnd):
                            closed = now
                            ok = u.PostMessageW(hwnd,0x0010,0,0)  # WM_CLOSE
                            print(json.dumps(dict(recovery='close',queued=bool(ok))),flush=True)
                # No UI fallback on a missing close acknowledgement. A dedicated
                # process hung on inspect.stop still has the hard stop deadline.
                if (now-start>=30 and (minimized is None or now-minimized>=1) and
                        (shown is None or now-shown>=5) and (closed is None or now-closed>=5)):
                    forced = True
                    stop_launched_game(run,launcher,end)
            except (OSError,ValueError) as e:
                # The game can disappear while the launcher is restoring.
                # Do not acquire another target, or abandon the restore wait.
                recovering = False
                print(json.dumps(dict(cleanup='no_further_actions',reason=type(e).__name__)),flush=True)
        time.sleep(.25)


def record_route_failure(session,exc):
    # Preserve the first failure even if the launcher subsequently times out.
    # Never log OS exception messages (which can include private paths).
    try:
        session.validate_lock()
        reason = str(exc) if type(exc) is ValueError else type(exc).__name__
        error = dict(pid=session.pid,reason=reason,time_ns=time.time_ns(),
                     latest_image=max((int(p.stem[-3:]) for p in
                                       session.folder.glob('inspect-[0-9][0-9][0-9].txt')),default=0),
                     requests_used=sum(1 for _ in session.folder.glob('*.req.used')))
        if reason=='expected design, got None' and 1<=error['latest_image']<=5:
            try:
                image=read_image(session.folder/f"inspect-{error['latest_image']:03}.ppm")
                error['all_black']=not image.any()
                error['bright_menu_pixels']=sum(int((crop(image,b).sum(2)>495).sum()) for b in REGIONS)
            except (OSError,ValueError):
                pass
        with (session.folder/'auto-ac-test-error.json').open('x',encoding='utf-8') as stream:
            json.dump(error,stream)
    except (OSError,ValueError):
        pass  # Never mask the original failure or interfere with cleanup.


def archive_logs(session):
    session.validate_lock()
    source=ADDONS/'AC6VR.log'
    require(source.is_file() and source.absolute()==source.resolve(),'missing session log')
    payload=source.read_bytes()
    text=payload.decode('utf-8',errors='replace').replace('\r\n','\n')
    validate_run(session.folder,session.pid,text)
    files={source.name:payload}
    # Auxiliary logs lack the directory name. Require both the launch time
    # window and the render thread that created this particular recording.
    owner=re.search(rb'\[\s*(\d+)\].*AC TEST directory created:',payload)
    for name,marker in (('boot.log',b'Garage keyboard simulation ready'),
                        ('ReShade.log',b"Initializing crosire's ReShade")):
        path=ADDONS.parent/name
        if not owner or not path.is_file() or path.absolute()!=path.resolve():
            continue
        if path.stat().st_mtime_ns//100+FILETIME_EPOCH<session.born:
            continue
        data=path.read_bytes()
        if re.search(rb'\[\s*'+owner[1]+rb'\].*'+re.escape(marker),data):
            files[name]=data
    # Do not fall back to the newest directory or overwrite older evidence.
    session.validate_lock()
    require(source.read_bytes()==payload,'session log changed during archival')
    for name,data in files.items():
        with (session.folder/name).open('xb') as out:
            out.write(data)
    return sorted(files)


def finish_session(session,config,baseline,dedicated,generation):
    report=dict(launcher_exited=True,save_backup=generation,settings_and_ordinary_saves_verified=False,
                dedicated_files_verified=False)
    prior_error=sys.exc_info()[0] is not None
    try:
        report['settings_and_ordinary_saves_verified']=snapshot(config,check_dedicated=False)==baseline
        profile,files=dedicated_snapshot(config)
        require(profile==dedicated[0],'dedicated profile changed')
        report.update(dedicated_files_verified=True,
                      dedicated_changed=[k for k,v in files.items() if v!=dedicated[1][k]],
                      dedicated_size_changed=[k for k,v in files.items() if v[0]!=dedicated[1][k][0]])
        require(report['settings_and_ordinary_saves_verified'],'settings or ordinary saves changed')
    finally:
        save_failure=sys.exc_info()[0] is not None
        try:
            if session is not None:
                report.update(session=session.folder.name,pid=session.pid)
                report['logs']=archive_logs(session)
                with (session.folder/'auto-ac-test-summary.json').open('x',encoding='utf-8') as stream:
                    json.dump(report,stream)
        except (OSError,ValueError) as exc:
            report['archive_error']=type(exc).__name__
            if not prior_error and not save_failure:
                raise
        finally:
            print(json.dumps(report),flush=True)


def recording_closed(log):
    stopped=re.search(r'AC TEST OPERATION recording stopped, camera=1\b',log)
    return bool(stopped and re.search(r'Inspection closed after \d+ images\b',log[stopped.end():]))


def recording_timeout_reason(session):
    # Classify the deadline using this recording only. Even if both completion
    # markers are present, launcher exit and settings restoration are pending.
    try:
        session.validate_lock()
        source=ADDONS/'AC6VR.log'
        require(source.is_file() and source.absolute()==source.resolve(),'missing session log')
        log=source.read_text(encoding='utf-8',errors='replace')
        validate_run(session.folder,session.pid,log)
        if recording_closed(log):
            return 'launcher exit timeout after recording closed'
    except (OSError,ValueError):
        pass
    return 'recording timeout'


def diagnose(folder):
    """Read a closed recording only. No reference images, live logs or desktop."""
    match=re.fullmatch(r'ac-test-\d{8}-\d{6}-(\d+)',folder.name)
    require(match is not None,'unexpected session name')
    pid=int(match[1])
    def read(name):
        path=folder/name
        require(path.is_file() and path.absolute()==path.resolve(),'missing or linked '+name)
        return path.read_text(encoding='utf-8',errors='replace')
    log=read('AC6VR.log')
    validate_run(folder,pid,log)
    result=dict(mode='diagnose',session=folder.name,pid=pid,
                inspected=len(re.findall(r'Inspection \d+ ready frame=',log)),
                accepted='AC TEST recording accepted on image ' in log,
                recorded='AC TEST OPERATION recording stopped, camera=1' in log,
                display_saved='AC TEST display: saved' in log,
                closed='Inspection closed' in log)
    for name,key in (('auto-ac-test-error.json','failure'),('auto-ac-test-summary.json','checks')):
        if (folder/name).exists():
            record=json.loads(read(name))
            require(isinstance(record,dict) and record.get('pid')==pid and
                    record.get('session',folder.name)==folder.name,'mismatched '+name)
            result[key]=record
    if result.get('failure',{}).get('reason')=='recording timeout' and recording_closed(log):
        # Earlier builds checked only the launcher. Archived logs can contain
        # later cleanup events, so don't claim these predate the timeout.
        result['timeout_context']='recording closed in archived log; check launcher exit'
    # Closed pre-combat archives only. In Phase::Saving the image counter
    # has advanced but the next ticket has not yet been published. Keep the
    # launcher error intact and never use a late loss of focus after combat.
    failure=result.get('failure',{})
    n=failure.get('latest_image')
    if (failure.get('reason')=='launcher exited early' and not result['accepted'] and
            not result['recorded'] and 'AC TEST OPERATION combat window ' not in log and
            type(n) is int and 1<=n<=80 and n==result['inspected'] and
            log.count('Inspection trainer stopped')==log.count('Inspection closed')==1):
        owner=re.search(r'\[\s*(\d+)\].*AC TEST directory created:',log)
        if owner:
            prefix=r'\[\s*'+owner[1]+r'\].*'
            ready=re.search(prefix+rf'Inspection {n} ready frame=\d+ stage=3$',log,re.M)
            stopped=re.search(prefix+r'Inspection trainer stopped image=(\d+) '
                              r'reason=(focus|surface-or-stale) phase=([0-3])$',log,re.M)
            closed=re.search(prefix+r'Inspection closed after (\d+) images$',log,re.M)
            if (ready and stopped and closed and owner.start()<ready.start()<stopped.start()<closed.start()
                    and int(stopped[1])==int(closed[1])==n+(stopped[3]=='1')<=80):
                result['inspection_stop']=dict(image=int(stopped[1]),reason=stopped[2],
                                               phase=int(stopped[3]),last_ready=n)
    trials=re.findall(r'AC TEST strafe trial elapsed=(\d+) consumed=(-?\d+) pads=(-?\d+) '
                      r'eligible=(\d+) valid=(\d+) spawn=(\d+)',log)
    if trials:
        ms,mask,pads,eligible,valid,spawn=map(int,trials[-1])
        result['strafe']=dict(ms=ms,consumed=mask,pads=pads,eligible=eligible,valid=valid,spawn=spawn,
                              prior_mask=max((int(t[1]) for t in trials if int(t[1])>=0),default=0))
        if mask<0:
            previous=log.partition('AC TEST strafe trial elapsed='+str(ms)+' consumed=-1')[0]
            if pads!=0:
                reason='controller check'
            elif eligible and not valid and ms>=2500 and 'AC TEST display:' not in previous:
                reason='display not ready'
            elif not eligible:
                reason='lost eligibility'
            elif not valid and ms>=2500:
                reason='camera or training validation'
            elif ms<2500:
                reason='boot or input guard before movement'
            else:
                reason='input or movement guard'
            owner=re.search(r'\[\s*(\d+)\].*AC TEST directory created:',log)
            if owner and (folder/'boot.log').exists():
                boot=read('boot.log')
                prefix=r'\[\s*'+owner[1]+r'\].*'
                ready=re.search(prefix+'Garage keyboard simulation ready',boot)
                if ready:
                    denied=re.findall(prefix+r'Garage strafe denied reason=([a-z-]+)\b',boot[ready.end():])
                    if len(denied)==1:
                        result['strafe']['boot_reason']=denied[0]
            result['strafe']['stop_context']=reason
    return result


class NoTurn:
    """--background: the desktop is never used, so no turn is taken."""
    failed = False
    acquired = None

    def guard(self):
        pass

    def release(self):
        pass


def live_once(refs,arrival,helper,config,trainer=None,background=False):
    validate_diagnostics(os.environ, trainer=trainer is not None)
    require(helper.is_file() and helper.name=='desktop_turn.py','desktop turn helper unavailable')
    baseline = preflight(config)
    dedicated = dedicated_snapshot(config)
    if trainer is not None:
        addon = (ADDONS/'AC6VR.addon64').read_bytes()
        require(all(verb.encode('ascii') in addon for verb,_,_ in TRAINER), 'trainer support not deployed')
    generation = backup_generation(config)
    print(json.dumps(dict(save_backup=generation)),flush=True)
    before = set(ADDONS.glob('ac-test-*'))
    turn = NoTurn() if background else DesktopTurn(helper)
    launcher = session = None
    try:
        turn.guard()
        if not background:
            require(foreground_window()[1], 'desktop owner unavailable')
        # The launcher owns the sole notification (one tone, then 5 s before the
        # game starts; foreground run), offline save and WINDOW restore.
        earliest = time.time_ns()//100+FILETIME_EPOCH
        env = dict(os.environ, AC6VR_BACKGROUND='1') if background else None
        launcher = subprocess.Popen([ROOT/'AC6VR.exe','--ac-test-operation'],
            cwd=ROOT,env=env,creationflags=subprocess.CREATE_NO_WINDOW)
        start = time.monotonic()

        def guard():
            turn.guard()
            require(launcher.poll() is None,'launcher exited early')
            require(time.monotonic()-start<245,'session timeout')

        while not session:
            guard()
            require(time.monotonic()-start<70,'no new OPERATION session')
            session = new_operation(before,earliest)
            if not session:
                time.sleep(.2)
        folder,pid = session.folder,session.pid
        cfg = config.read_text(encoding='utf-16-le')
        for key,value in (('ScreenMode','WINDOW'),('Resolution-WindowScreenWidth','1920'),
                          ('Resolution-WindowScreenHeight','1080')):
            require(f'<{key}>{value}</{key}>' in cfg,'unexpected '+key)
        print(json.dumps(dict(session=folder.name,pid=pid)),flush=True)
        report = live(folder,refs,pid,arrival,guard,trainer=trainer,launched=start,identity=session)
        while launcher.poll() is None:
            turn.guard()
            if time.monotonic()-start>=245:
                raise ValueError(recording_timeout_reason(session))
            time.sleep(.25)
        log = (ADDONS/'AC6VR.log').read_text(encoding='utf-8',errors='replace')
        require(launcher.returncode==0 and 'AC TEST directory created: '+folder.name+'\n' in log
                and 'AC TEST OPERATION recording stopped, camera=1' in log and 'Inspection closed' in log
                and not (folder/'inspect.stop').exists(), 'recording not completed')
        return dict(report,result='finished',session=folder.name,hud=(folder/'display.ac6hud').is_file())
    except Exception as exc:
        if session is not None:
            record_route_failure(session,exc)
        raise
    finally:
        try:
            if launcher is not None:
                if launcher.poll() is None:
                    wait_for_launcher(session,launcher,turn)
                finish_session(session,config,baseline,dedicated,generation)
        finally:
            turn.release()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path,nargs='?')
    parser.add_argument('--reference',type=Path)
    parser.add_argument('--trainer-reference',type=Path,
                        help='opt in to reviewed trainer AC with AI off, only with --live-once')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--diagnose',action='store_true',help='inspect the archived session logs only')
    mode.add_argument('--live',action='store_true')
    mode.add_argument('--live-once',action='store_true',help='reserve the desktop and launch one offline measurement')
    parser.add_argument('--pid',type=int)
    parser.add_argument('--background',action='store_true',
                        help='with --live-once: no tone and no desktop turn; the game stays behind other '
                             'windows with physical input isolated (AC6VR_BACKGROUND=1, AC6VRBoot 41c+)')
    args = parser.parse_args()
    if args.background and not args.live_once:
        parser.error('--background requires --live-once')
    if args.diagnose == (args.reference is not None):
        parser.error('supply --reference except with --diagnose')
    if args.trainer_reference is not None and not args.live_once:
        parser.error('--trainer-reference requires --live-once')
    if args.live != (args.pid is not None):
        parser.error('--live and --pid are required together')
    if args.live_once == (args.folder is not None):
        parser.error('supply a session folder except with --live-once')
    try:
        if args.diagnose:
            print(json.dumps(diagnose(args.folder)))
            return 0
        refs = reference(args.reference)
        if args.live or args.live_once:
            sys.path.insert(0,str(ROOT/'tools'))
            import ac_test_arrival
            if args.live_once:
                py = Path.home()/'.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'
                require(Path(sys.executable).samefile(py),'use the bundled Python for the shared desktop')
                helper = Path(os.environ['LOCALAPPDATA'])/'CodexClaudeDesktopTurn/desktop_turn.py'
                config = Path(os.environ['APPDATA'])/'ArmoredCore6/GraphicsConfig.xml'
                trainer = trainer_reference(args.trainer_reference) if args.trainer_reference is not None else None
                global BACKGROUND
                BACKGROUND = args.background
                report = live_once(refs,ac_test_arrival,helper,config,trainer,background=args.background)
            else:
                report = live(args.folder,refs,args.pid,ac_test_arrival)
        else:
            report = replay(args.folder,refs)
        print(json.dumps(report))
        return 0
    except (OSError,ValueError,ImportError,KeyError,subprocess.TimeoutExpired) as exc:
        reason = type(exc).__name__ if isinstance(exc,(OSError,subprocess.TimeoutExpired)) else str(exc)
        print(json.dumps(dict(result='stopped',reason=reason)),file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
