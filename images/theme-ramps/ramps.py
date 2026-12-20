import json
from PIL import Image, ImageDraw, ImageFont
FLOOR, CEIL = -60.0, 6.0
P = [
 dict(id="ghovlz-gold", name="GHOVLZ Gold (default)", desc="Confirmed palette: muted gold on warm charcoal, warming to goldenrod and amber near 0 dB, red clip.",
      stops=[(-60,"#5C4B1F"),(-30,"#8C7430"),(-18,"#B49637"),(-9,"#C9A43A"),(-3,"#DAA520"),(0,"#FF821E"),(6,"#DC2828")],
      bg="#14120E", unlit="#221D16", gap="#0A0A0A", hold="#E5BD80", clip="#DC2828", rms="#D1BCAC", gapPx=1, segPx=4),
 dict(id="led-classic", name="LED Classic (mixer concept)", desc="Green to yellow to amber to red LED ladder from 11-mixer-warm-v2; offered while the meter colour question is open.",
      stops=[(-60,"#2E7D32"),(-24,"#43A047"),(-12,"#C0CA33"),(-6,"#F2B134"),(-3,"#F57C00"),(0,"#DC2828"),(6,"#DC2828")],
      bg="#14120E", unlit="#1B1A15", gap="#0A0A0A", hold="#F5F5F5", clip="#DC2828", rms="#F5F5F5", gapPx=1, segPx=4),
 dict(id="mono-gold", name="Mono Gold", desc="One flat muted gold for every segment; only the clip lamp and segments above 0 dB turn red. Calmest look.",
      stops=[(-60,"#B49637"),(0,"#B49637"),(0.01,"#DC2828"),(6,"#DC2828")],
      bg="#14120E", unlit="#201B14", gap="#0A0A0A", hold="#DAA520", clip="#DC2828", rms="#6E5C24", gapPx=1, segPx=4),
 dict(id="ember", name="Ember", desc="Heat ramp: deep oxblood through burnt orange to glowing amber; a hotter warm-brand alternative.",
      stops=[(-60,"#5E2412"),(-36,"#7A2410"),(-18,"#A8361A"),(-9,"#D2501E"),(-3,"#FF821E"),(0,"#FFB43C"),(6,"#DC2828")],
      bg="#120D0A", unlit="#1E1511", gap="#070707", hold="#FFE2B0", clip="#DC2828", rms="#FFB43C", gapPx=1, segPx=4),
 dict(id="high-contrast", name="High Contrast (accessibility)", desc="Bone white to yellow to orange on pure black with wider gaps; white and yellow segments are 13:1 or better against black, orange and red 5.6:1 or better, red clip.",
      stops=[(-60,"#F5F5F5"),(-18,"#F5F5F5"),(-17.99,"#FFD400"),(-6,"#FFD400"),(-5.99,"#FF8C00"),(0,"#FF8C00"),(0.01,"#FF2D2D"),(6,"#FF2D2D")],
      bg="#000000", unlit="#1A1A1A", gap="#000000", hold="#FFFFFF", clip="#FF2D2D", rms="#3A3A3A", gapPx=2, segPx=5),
 dict(id="amber-glow", name="Amber Glow (EQ preset)", desc="The GHOVLZ-EQ factory ramp 'Amber Glow' (RampPresetStore.cpp:99-101), mapped from 0..1 onto -60..+6 dB, with the bottom stop lifted from #0A0500 so quiet signal stays visible.",
      stops=[(-60,"#4A2A08"),(-50,"#5A320A"),(-60+0.45*66,"#A0500A"),(-60+0.75*66,"#F0A028"),(6,"#FFF0B4")],
      bg="#14120E", unlit="#1C1812", gap="#0A0A0A", hold="#FFF0B4", clip="#DC2828", rms="#F0A028", gapPx=1, segPx=4),
]
def hx(h): h=h.lstrip('#'); return tuple(int(h[i:i+2],16) for i in (0,2,4))
def at(p,db):
    s=p["stops"]
    if db<=s[0][0]: return hx(s[0][1])
    for (d0,c0),(d1,c1) in zip(s,s[1:]):
        if db<=d1:
            u=(db-d0)/max(1e-6,d1-d0); a,b=hx(c0),hx(c1)
            return tuple(round(a[i]+(b[i]-a[i])*u) for i in range(3))
    return hx(s[-1][1])
def lum(c):
    def l(x):
        x/=255; return x/12.92 if x<=0.04045 else ((x+0.055)/1.055)**2.4
    r,g,b=c; return 0.2126*l(r)+0.7152*l(g)+0.0722*l(b)
def cr(a,b):
    la,lb=lum(a),lum(b); return (max(la,lb)+0.05)/(min(la,lb)+0.05)
F=ImageFont.truetype('/workspace/daw2/assets/fonts/SourceSans3-Regular.ttf',13)
FB=ImageFont.truetype('/workspace/daw2/assets/fonts/Barlow-SemiBold.ttf',17)
def meter(d,x,y,w,h,p,peak,rms,hold,clipped):
    d.rectangle([x,y,x+w-1,y+h-1],fill=hx(p["bg"]))
    seg,gap=p["segPx"],p["gapPx"]; n=h//(seg+gap)
    for i in range(n):
        y1=y+h-i*(seg+gap); y0=y1-seg
        db=FLOOR+(i+0.5)/n*(CEIL-FLOOR)
        lit=db<=peak
        d.rectangle([x,y0,x+w-1,y1-1],fill=at(p,db) if lit else hx(p["unlit"]))
        if db<=rms:  # RMS inner bar
            ix=x+w//2-max(1,w//6); d.rectangle([ix,y0,ix+2*max(1,w//6)-1,y1-1],fill=hx(p["rms"]))
    hy=y+h-int((hold-FLOOR)/(CEIL-FLOOR)*h); d.rectangle([x,hy-1,x+w-1,hy],fill=hx(p["hold"]))
    d.rectangle([x,y-10,x+w-1,y-5],fill=hx(p["clip"]) if clipped else hx(p["unlit"]))
def card(p):
    W,H=360,430; im=Image.new('RGB',(W,H),hx("#0A0A0A")); d=ImageDraw.Draw(im)
    d.rounded_rectangle([4,4,W-5,H-5],8,fill=hx("#161311"),outline=hx("#3C3732"))
    d.text((16,12),p["name"],font=FB,fill=hx("#F5F5F5"))
    top,h=64,320
    for db in (6,0,-6,-12,-18,-24,-36,-48,-60):
        yy=top+h-int((db-FLOOR)/(CEIL-FLOOR)*h); d.text((16,yy-8),f"{db:+d}" if db else " 0",font=F,fill=hx("#A39890"))
        d.line([44,yy,50,yy],fill=hx("#3C3732"))
    sets=[(-8,-17,-4,False),(-11,-20,-6,False),(2,-6,3,True),(-1,-9,1,True)]
    xs=[58,86,170,198]
    for (pk,rm,hd,cl),xx in zip(sets,xs): meter(d,xx,top,24,h,p,pk,rm,hd,cl)
    d.text((58,top+h+8),"L   R  playing",font=F,fill=hx("#A39890")); d.text((170,top+h+8),"L   R  clipping",font=F,fill=hx("#A39890"))
    # swatch ramp strip
    for i in range(320):
        db=FLOOR+i/319*(CEIL-FLOOR); d.line([290,top+h-i,330,top+h-i],fill=at(p,db))
    d.text((282,top+h+8),"ramp",font=F,fill=hx("#A39890"))
    return im
cards=[]
for p in P:
    im=card(p); im.save(f'/workspace/theme-ramps/meter-{p["id"]}.png'); cards.append(im)
    lit=[at(p,FLOOR+(i+0.5)/66*66) for i in range(66)]
    p["minContrastLitVsBg"]=round(min(cr(c,hx(p["bg"])) for c in lit),2)
    p["clipVsBg"]=round(cr(hx(p["clip"]),hx(p["bg"])),2)
sheet=Image.new('RGB',(3*360,2*430),hx("#0A0A0A"))
for i,c in enumerate(cards): sheet.paste(c,((i%3)*360,(i//3)*430))
sheet.save('/workspace/theme-ramps/meter-ramps-overview.png')
json.dump({"floorDb":FLOOR,"ceilDb":CEIL,"profiles":P},open('/workspace/theme-ramps/meter-ramps.json','w'),indent=1)
for p in P: print(p["id"],p["minContrastLitVsBg"],p["clipVsBg"])
