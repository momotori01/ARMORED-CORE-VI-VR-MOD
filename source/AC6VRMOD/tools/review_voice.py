"""Offline speech fixture -> local TX, packet, RX, panned stereo. No audio device."""
import sys
import wave
import subprocess
from pathlib import Path
from datetime import datetime

import numpy as np
from PIL import Image,ImageDraw

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from review_cores import font,AA
from archive_reviews import GALLERY,index

def demo(path):
    with wave.open(str(path),'rb') as w:
        if w.getnchannels()!=1 or w.getsampwidth()!=2 or w.getnframes()>w.getframerate()*5:
            raise ValueError('Short PCM16 mono sample required')
        src=np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)/32768
        rate=w.getframerate()
    speech=np.interp(np.arange(3*48000)*rate/48000, np.arange(len(src)),src,right=0)
    if np.max(np.abs(speech))<.001:raise ValueError('Silent source')
    speech*=.64/np.max(np.abs(speech))
    raw=root/'build/voice-input.f32'
    dest=root/'build/voice-output.f32'
    np.tile(speech,2).astype('<f4').tofile(raw)
    subprocess.run([root/'build/Release/voice_test.exe','--audition',raw,dest],check=True,timeout=10)
    samples=np.fromfile(dest,dtype='<f4').reshape(5,310,960,2)
    # One playout block and the short crossfade follow the TX boundary.
    if not np.array_equal(samples[1,:153],samples[2,:153]) or not np.array_equal(
            samples[0,242:],samples[2,242:]) or np.array_equal(samples[1,190:210],samples[2,190:210]):
        raise ValueError('1 AP follow-up did not extend and recover as expected')
    # Verify the speech drops out independently of the remaining radio hiss.
    opposite=root/'build/voice-opposite.f32'
    (-np.tile(speech,2)).astype('<f4').tofile(opposite)
    inverse=root/'build/voice-inverted.f32'
    subprocess.run([root/'build/Release/voice_test.exe','--audition',opposite,inverse],check=True,timeout=10)
    inverted=np.fromfile(inverse,dtype='<f4').reshape(samples.shape)
    quiet=np.all(samples[1]==inverted[1],axis=(1,2))&(np.max(np.abs(samples[0]),axis=(1,2))>.002)
    intervals=np.flatnonzero(np.diff(np.r_[False,quiet,False])).reshape(-1,2)
    print('Dropouts over active speech (ms)',[(20*int(a),20*int(b)) for a,b in intervals if b-a>=3])
    if sum(b-a>=3 for a,b in intervals)<2:
        raise ValueError('Missing speech interruptions')
    residual=np.sqrt(np.mean(samples[1,quiet]**2))
    print('Static in gaps (dBFS)',20*np.log10(max(1e-12,residual)))
    if not .0002<residual<.012:raise ValueError('Unexpected residual hiss')
    if not np.isfinite(samples).all() or np.max(np.abs(samples))>.75:
        raise ValueError('invalid output amplitude')
    if np.any(samples[-1,152:]) or not np.any(samples[-1,148:150]):
        raise ValueError('unexpected end of radio tail')
    rms=np.sqrt(np.mean(samples**2,axis=(1,2)))
    if not np.all(rms[:,0]>rms[:,1]):raise ValueError('incorrect speaker position')
    print('RMS per ear',rms)
    folder=GALLERY/(datetime.now().strftime('%Y%m%d-%H%M%S')+'_VC音声')
    folder.mkdir(parents=True)
    with wave.open(str(folder/'radio-comparison.wav'),'wb') as w:
        w.setparams((2,2,48000,0,'NONE',''))
        w.writeframes(np.rint(samples*32767).astype('<i2').tobytes())
    # Play a single utterance twice with a short pause, without cutting off longer fixtures.
    end=min(150,12+int(np.flatnonzero(np.max(np.abs(samples[0,:150]),axis=(1,2))>.001)[-1]))
    quick=np.concatenate((samples[0,:end],np.zeros_like(samples[0,:12]),samples[1,:end]))
    with wave.open(str(folder/'radio-short.wav'),'wb') as w:
        w.setparams((2,2,48000,0,'NONE',''))
        w.writeframes(np.rint(quick*32767).astype('<i2').tobytes())
    im=Image.new('RGB',(1100*AA,632*AA),'#0c131b')
    d=ImageDraw.Draw(im)
    def label(x,y,s,size,color):
        d.text((x*AA,y*AA),s,anchor='lm',font=font(size,bold=size>20),fill=color)
    label(28,38,'機体通信　受信音の比較',24,'#edf4ff')
    label(685,38,'合成音声　／　正面左のスピーカー',16,'#a2bbcf')
    for j in range(5):
        y=120+j*104
        color=['#69e4c8','#efb568','#ff986c','#e28d64','#f16b69'][j]
        label(28,y,['通常','大ダメージ','＋ 1 AP 被弾','ACS負荷限界','撃墜'][j],18,color)
        for tick in range(7):
            x=172+882*tick/6.2
            d.line([(x*AA,(y-45)*AA),(x*AA,(y+45)*AA)],fill='#304050',width=AA)
            if j==4:label(x,604,f'{tick} s',14,'#a2bbcf')
        if j in (1,2):
            for a,b,c in [(.04,3.04,color)]+([(1.8,4.8,'#ff796a')] if j==2 else []):
                d.line([((172+882*s/6.2)*AA,(y-42)*AA) for s in (a,b)],fill=c,width=3*AA)
                d.ellipse(((168+882*a/6.2)*AA,(y-46)*AA,(176+882*a/6.2)*AA,(y-38)*AA),fill=c)
            label(864 if j==2 else 614,y-39,'復帰',14,color)
        peaks=np.max(np.abs(samples[j,:,:,0].reshape(930,-1)),axis=1)
        for k,v in enumerate(peaks):
            x=(172+882*k/930)*AA
            h=min(44,v*162)*AA
            d.line([(x,y*AA-h),(x,y*AA+h)],fill=color,width=AA)
    label(722,536,'通信途絶',16,'#f16b69')
    im.resize((1100,632),Image.Resampling.LANCZOS).save(folder/'levels.png')
    index()
    print(folder)

if __name__=='__main__':
    demo(Path(sys.argv[1]))
