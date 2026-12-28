"""Check the real marker projection against synthetic targets at known distances."""
from pathlib import Path
import subprocess
import sys
from PIL import Image,ImageDraw

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from review_cores import font,AA
from archive_reviews import archive

def check():
    raw=subprocess.check_output([ROOT/'build/Release/stereo_test.exe','--marker-preview'],
                                text=True,timeout=12)
    actual={}
    for line in raw.splitlines():
        t,e,k,*coords=line.split()
        key=(int(t),int(e),int(k))
        if key in actual or len(coords)!=6:
            raise ValueError('ambiguous marker')
        actual[key]=tuple(map(float,coords))
    expected=set()
    for t in range(1,20):
        for e in range(2):
            x=(t-1)*.01+(2*e-1)*.032
            for k,(u,v,z) in enumerate([(-.52,.14,2),(3,-1,8),(0,0,12)]):
                if k==0 and -.195<=(x+u)/z<=-.165:
                    continue
                expected.add((t,e,k))
                a,b,l,top,r,bottom=actual[t,e,k]
                if not (abs(x+(2*a-1)*z-u)<1.e-5 and abs((.5-b)*z-v)<1.e-5
                        and abs((l+r)*.5-a)<1.e-6 and abs((bottom if k==0 else (top+bottom)*.5)-b)<1.e-6):
                    raise ValueError('target drift')
    if set(actual)!=expected:
        raise ValueError('occluded marker present')
    print('19 stereo pairs, %d anchors verified'%len(actual))
    return actual

def draw(data):
    w,h=604,302
    out=Image.new('RGB',(1300*AA,816*AA),'#091119')
    d=ImageDraw.Draw(out)
    def text(x,y,s,n=18,c='#dceaf4'):
        d.text((x*AA,y*AA),s,font=font(n,bold=n>20),fill=c,anchor='lm')
    text(32,32,'敵HP・照準・目的地　両眼の投影検査',26)
    text(910,32,'模擬座標　／　眼の間隔 64 mm',18,'#9fbac9')
    for row,t in enumerate((1,19)):
        for e in range(2):
            X,Y=32+e*632,102+row*351
            text(X,Y-22,('左眼' if not e else '右眼')+('　正面' if not row else '　頭を右へ 18 cm 移動'))
            def p(x,y):return ((X+x*w)*AA,(Y+y*h)*AA)
            d.rectangle([p(0,0),p(1,1)],fill='#11212d')
            for i in range(1,10):
                d.line([p(i/10,0),p(i/10,1)],fill='#203747',width=AA)
                if i%2==0:d.line([p(0,i/10),p(1,i/10)],fill='#203747',width=AA)
            x=(t-1)*.01+(2*e-1)*.032
            col=.5+(-.18-x)/2
            d.rectangle([p(col-.0075,.1),p(col+.0075,1)],fill='#6a7f8d')
            for k in range(3):
                if (t,e,k) not in data:continue
                a,b,l,top,r,bot=data[t,e,k]
                if k==0:
                    d.rectangle([p(l,top),p(r,bot)],fill='#ff986c')
                elif k==1:
                    d.line([p(l,b),p(a,top),p(r,b),p(a,bot),p(l,b)],fill='#57e6da',width=AA*2)
                else:
                    d.ellipse([p(l,top),p(r,bot)],outline='#edf7ff',width=AA*2)
            text(X+12,Y+h-24,'敵HP 表示' if (t,e,0) in data else '敵HP 遮蔽',15,'#ffb28c')
    text(32,790,'灰色の柱 1 m　／　敵HP 2 m　／　目的地 8 m　／　機体正面の照準 12 m　　　検査用の記号で表示',16,'#a8c1d0')
    path=ROOT/'build/marker-parallax.png'
    out.resize((1300,816),Image.Resampling.LANCZOS).save(path)
    return path

if __name__=='__main__':
    archive([draw(check())],'照準と遮蔽')
