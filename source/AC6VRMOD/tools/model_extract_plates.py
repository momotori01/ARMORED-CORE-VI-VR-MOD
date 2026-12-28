"""Local review sheets for a single completed model capture."""
import re

import numpy as np
from PIL import Image, ImageDraw

from review_cores import font


def session_label(folder):
    match = re.fullmatch(r"core-(\d{4})(\d\d)(\d\d)-(\d\d)(\d\d)(\d\d)-(\d+)", folder)
    if not match:
        return "LOCAL SESSION"
    year, month, day, hour, minute, second, pid = match.groups()
    return f"{year}-{month}-{day}   {hour}:{minute}:{second}    /    PID {pid}"


def plates(out, report, data, shells, probes):
    summary = report["catalog"]
    p = probes
    img = d = None
    bg='#09161f';fg='#eef6fb';dim='#9eb6c7';good='#66dbc6';bad='#ff9678';yellow='#ffe16b';pink='#ff9bab';blue='#72bff9';lilac='#c6a0ff'
    inks=dict(seat='#f2b762',pedals='#64e1c9',levers='#64e1c9',console='#699bb5',curve='#a5a5cc')
    names=['座席','操縦桿','ペダル','操作盤','曲面']
    images=[]
    def new(w,h):
        nonlocal img,d
        img=Image.new('RGB',(w*2,h*2),bg)
        d=ImageDraw.Draw(img)
    fonts={}
    def text(x,y,s,color=fg,size=18,bold=False,anchor='lm',mono=False):
        key=(size,mono,bold)
        if key not in fonts: fonts[key]=font(size,mono,bold)
        d.text((x*2,y*2),s,color,font=fonts[key],anchor=anchor)
    def box(x,y,w,h,c):
        d.rectangle((2*x,2*y,2*(x+w),2*(y+h)),c)
    def save(name):
        target=out/name
        img.resize((img.width//2,img.height//2),Image.Resampling.LANCZOS).save(target)
        images.append(target)
    def title(s):
        text(34,41,s,fg,30,True)
        coverage = (f"ACS1 ONLY    /    {len(shells)} of {len(summary)}" if report["shell_only"]
                    else f"ACP1   {len(data)}    /    ACS1   {len(shells)}    /    {len(set(data)|set(shells))} of {len(summary)}")
        text(1756,42,coverage,good,22,True,'rm',True)
    def num(x,y,value):
        text(x,y,'—' if value is None else f'{value:+.1f}',dim if value is None else good if value>=0 else bad,21,True,'rm',True)

    # One row per registered model. Never take a socket or seat from a shell.
    counts = report["status_counts"]
    new(1790, 1360)
    text(34, 42, "純正コアの実測状況　／　登録機種との照合", fg, 30, True)
    text(1750, 44, session_label(report["session"]), dim, 20, True, "rm", True)
    if report["shell_only"]:
        text(36, 97, f"ACS1 専用検査　　外形 {counts['shell']} 機　　ACP1 は検査対象外", blue, 20, True)
    else:
        text(36, 97, f"骨格付き　{counts['rig']} 機", good, 20, True)
        text(314, 97, f"外形のみ　{counts['shell']} 機", blue, 20, True)
        text(596, 97, f"未確認　{counts['unverified']+counts['conflict']} 機", dim, 20)
        text(1750, 97, "寸法は同一回の参照頂点。肩幅は左右の付け根の間隔。", dim, 18, anchor="rm")
    box(26, 138, 1738, 67, "#163145")
    text(42, 171, "BD　　 コア名", fg, 18, True)
    text(351, 171, "確認できた内容", fg, 18, True)
    columns = (658, 792, 905, 1056, 1190, 1326, 1462, 1604, 1740)
    for x, label in zip(columns, ("Sample", "Frame", "Dst", "点数", "幅", "高さ", "奥行き", "肩幅", "首の高さ")):
        text(x, 171, label, fg, 18, True, "rm")
    for i, entry in enumerate(summary):
        y = 234+i*56
        model, status = entry["id"], entry["status"]
        if i % 2 == 0:
            box(26, y-26, 1738, 52, "#102533")
        text(40, y, str(model), dim, 19, True, mono=True)
        text(116, y, entry["name"], fg, 20, True, mono=True)
        if status == "rig":
            r, xyz, joints, eye, _ = data[model]
            label = "骨格＋外形" if not entry["acs1"] else "骨格＋外形 ※"
            color = good
            extra = (r["arm_span"], joints[2, 1]-eye[1])
        elif status == "shell":
            r, xyz = shells[model]
            label, color, extra = "外形のみ", blue, (None, None)
        else:
            label = {"conflict":"点群の不一致", "unverified":"未確認", "no_shell":"ACS1 なし"}[status]
            text(351, y, label, bad if status == "conflict" else dim, 18)
            continue
        text(351, y, label, color, 18, True)
        h = r["capture"]
        values = [str(h["sample"]), str(h["frame"]), str(h["dst"]), f"{len(xyz):,}"]
        values.extend("—" if v is None else f"{v:.3f}" for v in (*r["size"], *extra))
        for x, value in zip(columns, values):
            text(x, y, value, dim if value == "—" else fg, 20, False, "rm", True)
    text(34, 1211, "寸法は m。首の高さは現行視点を基準に計算。外形のみの機種では関節位置や座席を推定しない。", fg, 19)
    text(34, 1260, "ACP1 は外形と基準骨格6点、ACS1 は外形のみ。※ 両形式の点群が一致した機種は1機として集計。", dim, 18)
    text(34, 1308, "最初の描画で参照した点群の範囲。外装の全面や奥の部品、装甲の厚みは含まれない場合がある。", dim, 18)
    save("00-coverage.png")

    if data:
        new(1790,1360)
        title('純正コアの実測照合　／　現行視点と等倍座席')
        text(34,93,'右・上・前を正とする静止姿勢。視点はモデル座標、首と左右の肩は視点からの差。肩幅は両付け根間の距離。',dim,19)
        box(26,126,1738,73,'#163145')
        for x,s in [(40,'コア番号・名称'),(298,'実測点数'),(432,'視点  (m)'),(664,'首  (cm)'),(875,'肩  (cm)'),(1140,'外形に対する最小余裕  (cm)')]:
            text(x,148,s,fg,18,True)
        for x,s in [(40,'BD'),(350,'点'),(421,'上'),(538,'前'),(647,'上'),(747,'前'),(840,'幅'),(947,'左 前'),(1055,'右 前')]+list(zip([1175,1310,1445,1580,1720],names)):
            text(x,181,s,dim,16,True,'mm')
        for i,q in enumerate(summary):
            m=q['id'];y=230+i*57
            if i%2==0:box(26,y-27,1738,54,'#102533')
            text(40,y,str(m),good if m in data else dim,20,True,mono=True)
            text(107,y,q['name'],fg if m in data else dim,17,True,mono=True)
            if q['same_points'] is False:
                text(315,y,'ACP1 と ACS1 の外形が不一致。要確認',bad,17)
                continue
            if m not in data:
                if m in shells:
                    shell, points = shells[m]
                    text(365,y,f'{len(points):,}',fg,18,False,'rm',True)
                    text(405,y,'ACS1  外形のみ　／　幅 %.2f　高さ %.2f　奥行き %.2f m' % tuple(shell['size']),dim,17)
                else:
                    text(315,y,'検証済みの点群なし',dim,16)
                continue
            r,xyz,j,e,_=data[m]
            text(365,y,f'{len(xyz):,}',fg,18,False,'rm',True)
            vals=[e[1],e[2],100*(j[2,1]-e[1]),100*(j[2,2]-e[2]),100*r['arm_span'],100*(j[4,2]-e[2]),100*(j[5,2]-e[2])]
            for ix,(x,v) in enumerate(zip([421,538,647,747,840,947,1055],vals)):
                text(x,y,f'{v:.3f}' if ix<2 else f'{v:.1f}',[yellow,yellow,pink,pink,fg,blue,lilac][ix],20,False,'mm',True)
            for x,k in zip([1214,1349,1484,1619,1759],p):
                q=r['margin_cm'][k]
                num(x,y,q['base'])
                if q['valid']==4 and q['low']<0<=q['high']:text(x-91,y,'※',yellow,15)
        text(34,1218,'緑は内側、橙は外側。BD_Root から高さ 10 cm ごとの点群の凸包で判定。曲面は描画式の境界を使用。',fg,19)
        text(34,1262,'※ 帯の起点をずらすと内外が逆転。変動表に4条件の範囲を掲載。出力のない機種は補完していない。',yellow,18)
        text(34,1306,'ガレージでの最初の描画に使われた頂点のみ。局所的な凹み、装甲の厚み、姿勢変化、機体内部の干渉は未確認。',dim,18)
        save('01-stock-fit.png')

        extent=np.max([np.ptp(np.vstack([xyz,j,e,p['curve']+e]),axis=0) for _,xyz,j,e,_ in data.values()],axis=0)
        scale=min(458/extent[0],232/extent[1],485/extent[2])
        for page,start in enumerate(range(0,len(data),4)):
            chosen=list(data)[start:start+4]
            new(1790,298+len(chosen)*296)
            title(f'視点・首・腕の付け根と等倍座席　／　{page+1:02d}')
            for x,lab,c in [(36,'視点',yellow),(160,'首',pink),(267,'左肩',blue),(402,'右肩',lilac),(540,'座席',inks['seat']),(680,'操縦桿・ペダル',good),(930,'操作盤',inks['console']),(1070,'モニター曲面',inks['curve']),(1330,'断面外の座席・操作系',bad)]:
                text(x,98,lab,c,18,True)
            for x,lab in [(36,'コア'),(242,'側面　機首 →'),(768,'背面　右腕 →'),(1267,'視点からの距離  (cm)'),(1520,'最小余裕  (cm)')]:
                text(x,152,lab,dim,17,True)
            box(611,152,scale,2,fg);text(617+scale,152,'1 m',fg,16)
            for i,m in enumerate(chosen):
                r,xyz,j,e,mark=data[m];top=182+i*296
                box(25,top,1740,284,'#102634' if i%2==0 else '#0e212e')
                text(39,top+41,str(m),good,27,True,mono=True)
                text(39,top+81,r['name'],fg,19,True,mono=True)
                text(39,top+132,f'{len(xyz):,} 点',dim,17)
                text(39,top+185,'視点 Y / Z  (m)',dim,16)
                text(39,top+220,f'{e[1]:.3f} / {e[2]:+.3f}',yellow,17,True,mono=True)
                v=np.vstack([xyz,j,e,p['curve']+e])
                center=(v.min(0)+v.max(0))/2
                for x,axis in [(482,2),(1006,0)]:
                    def project(a):
                        return np.rint(2*([x,top+142]+(a[..., [axis,1]]-center[[axis,1]])*[scale,-scale])).astype(int)
                    pts=project(xyz)
                    for shift in ([0,0],[1,0],[0,1]):
                        d.point((pts+shift).ravel().tolist(),'#7694a8')
                    for k in ['curve','console','levers','pedals','seat']:
                        a,t=mark[k]
                        if k=='curve':
                            a=p[k][:167*402].reshape(2,167,201,3)+e
                            for group in a:
                                edges=[group[:,0],group[:,-1]] if axis==2 else [group[np.arange(167),np.argmax(abs(group[:,:,0]),axis=1)]]
                                for cut in [group[0],group[-1],*edges]:
                                    d.line(project(cut).ravel().tolist(),inks[k],2)
                        else:
                            d.point(project(a).ravel().tolist(),inks[k])
                            d.point(project(a[t<0]).ravel().tolist(),bad)
                    d.line(project(j[[4,2,5]]).ravel().tolist(),'#657c93',2)
                    for pos,color in [(j[4],blue),(j[5],lilac),(j[2],pink),(e,yellow)]:
                        pixel=project(pos)
                        d.ellipse([*(pixel-10),*(pixel+10)],color,bg,2)
                rel=(j-e)*100
                for row,(name,v,ink) in enumerate([('首　上',rel[2,1],pink),('首　前',rel[2,2],pink),('左肩　上',rel[4,1],blue),('左肩　前',rel[4,2],blue),('右肩　上',rel[5,1],lilac),('右肩　前',rel[5,2],lilac)]):
                    text(1269,top+37+row*42,name,ink,17)
                    text(1465,top+37+row*42,f'{v:+.1f}',ink,20,True,'rm',True)
                for row,(k,name) in enumerate(zip(p,names)):
                    text(1522,top+37+row*42,name,fg,17)
                    num(1730,top+37+row*42,r['margin_cm'][k]['base'])
                text(1522,top+246,f"Frame {r['capture']['frame']}",dim,16,mono=True)
            text(33,209+296*len(chosen),'左右の肩が側面で重なる場合は背面図で確認。各機共通縮尺。前方が正、後方が負。',dim,18)
            text(33,252+296*len(chosen),'余裕は高さ10 cmごとの断面凸包に対する値。負なら外側、判定に必要な高さの点が足りない場合は「—」。',dim,18)
            save(f'{page+2:02d}-mounts.png')
        footer = 269 + 63*len(data)
        new(1790,footer+145)
        title('断面の取り方による最小余裕の変動　／　4条件の範囲')
        text(34,99,'高さ10 cmの帯を、BD_Root から上へ 0、2.5、5、7.5 cm ずらして比較。機体と座席は同じ位置に固定。単位 cm。',dim,20)
        box(26,144,1738,63,'#163145')
        text(42,175,'コア',fg,20,True)
        for i,name in enumerate(names):
            text(420+i*294,175,name,fg,20,True,'mm')
        for i,(m,(r,*_)) in enumerate(data.items()):
            y=242+i*63
            if i%2==0:box(26,y-29,1738,58,'#102533')
            text(42,y,f"{m}   {r['name']}",fg,19,True,mono=True)
            for x,k in enumerate(p):
                q=r['margin_cm'][k]
                if q['valid'] < 4:
                    text(420+x*294,y,'—',dim,20,anchor='mm')
                    continue
                lo,hi=q['low'],q['high']
                ink=yellow if lo<0<=hi else good if lo>=0 else bad
                text(420+x*294,y,f'{lo:+6.1f}  ~  {hi:+6.1f}',ink,22,True,'mm',True)
        text(34,footer,'緑　4条件で内側　　　橙　4条件で外側　　　黄　帯の起点により内外が逆転',fg,20,True)
        text(34,footer+55,'頂点が偏ると断面が小さく見え、離れた部位が入ると大きく見える。数値は外装との実際の衝突量とは異なる。',dim,18)
        text(34,footer+99,'点群と骨格がそろった機種だけを掲載。4条件のいずれかで標本不足なら「—」。',dim,18)
        save(f'{len(images):02d}-sensitivity.png')

    if shells:
        extent = np.max([r["size"] for r, _ in shells.values()], axis=0)
        scale = min(120., 450/extent[2], 225/extent[1], 440/extent[0])
        for page, start in enumerate(range(0, len(shells), 4)):
            ids = list(shells)[start:start+4]
            new(1790, 285+len(ids)*288)
            title(f"ACS1　／　外形の実測　{page+1:02d}")
            text(34,93,"関節なし。視点・接続点・座席は推定しない。記録された頂点の範囲を表示。各機共通縮尺。",dim,19)
            for x, label in ((35,"コア"), (265,"側面　機首 →"), (800,"背面　右腕 →"), (1290,"上面　機首 ↑")):
                text(x,148,label,fg,18,True)
            box(605,150,scale,2,fg)
            text(615+scale,150,"1 m",fg,16)
            for i, m in enumerate(ids):
                r, xyz = shells[m]
                top = 178+i*288
                box(26,top,1738,277,"#102634" if i%2==0 else "#0e212e")
                text(40,top+35,str(m),good,24,True,mono=True)
                text(40,top+72,r["name"],fg,20,True,mono=True)
                text(40,top+110,f"{len(xyz):,} 点",dim)
                for j,(label, size) in enumerate(zip(("幅","高さ","奥行き"),r["size"])):
                    text(40,top+154+j*39,label,dim)
                    text(129,top+154+j*39,f"{size:.3f} m",fg,18,mono=True)
                center = (xyz.min(0)+xyz.max(0))/2
                for x,h,v in ((493,2,1),(1000,0,1),(1515,0,2)):
                    # The top views use a separate common scale to fit the long axis.
                    factor = scale if v == 1 else min(scale,230/extent[2])
                    px = np.rint(2*([x,top+136]+(xyz[:,[h,v]]-center[[h,v]])*[factor,-factor])).astype(int)
                    for shift in ([0,0],[1,0],[0,1]):
                        d.point((px+shift).ravel().tolist(),"#8fbfd4")
            text(35,210+288*len(ids),"上面だけ別縮尺。上面の 1 m",dim)
            box(350,210+288*len(ids),min(scale,230/extent[2]),2,fg)
            text(35,251+288*len(ids),"最初の描画の参照位置。頂点のつながり、内部の空間、可動時の位置は含まない。",dim,18)
            save(f"{len(images):02d}-shells.png")
    return images
