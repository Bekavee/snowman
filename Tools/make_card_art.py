import io, re, sys, cairosvg
from PIL import Image, ImageDraw, ImageFilter
ROOT=sys.argv[1]; OUT=sys.argv[2]
cards={
 "ember_bolt":("lorc/fireball","fire"),"kindle":("lorc/burning-embers","fire"),"scorch":("lorc/burning-dot","fire"),
 "stoke":("lorc/fire-silhouette","fire"),"flame_lance":("lorc/fire-ray","fire"),"smolder":("lorc/heat-haze","fire"),
 "heat_wave":("lorc/fire-wave","fire"),"wildfire":("lorc/wildfires","fire"),"inferno":("carl-olsen/flame","fire"),
 "ash_ward":("lorc/fire-shield","fire"),"mend":("zeromancer/heart-plus","neutral"),"sunfall":("lorc/sunbeams","relic"),
 "boulder_toss":("delapouite/boulder-dash","stone"),"bulwark":("delapouite/stone-wall","stone"),"quake":("lorc/earth-crack","stone"),
 "crush":("lorc/heavy-fall","stone"),"grit":("lorc/fist","stone"),"spark":("lorc/spark-spirit","storm"),
 "static_charge":("sbed/electric","storm"),"chain_lightning":("lorc/lightning-branches","storm"),
 "thunderstorm":("lorc/lightning-storm","storm"),"static_field":("lorc/lightning-helix","storm"),
}
pal={"fire":((40,6,2),(230,80,10),(255,220,150)),"storm":((10,6,40),(110,80,240),(220,215,255)),
     "stone":((22,18,14),(140,120,90),(240,228,205)),"neutral":((10,24,18),(60,170,110),(220,255,230)),
     "relic":((40,22,0),(240,170,30),(255,245,200))}
W,H=512,384
for cid,(icon,el) in cards.items():
    svg=open(f"{ROOT}/{icon}.svg").read()
    svg=svg.replace('<path d="M0 0h512v512H0z"/>','')
    png=cairosvg.svg2png(bytestring=svg.encode(),output_width=300,output_height=300)
    ic=Image.open(io.BytesIO(png)).convert("RGBA")
    dark,mid,light=pal[el]
    bg=Image.new("RGB",(W,H))
    d=ImageDraw.Draw(bg)
    for y in range(H):
        t=y/H
        d.line([(0,y),(W,y)],fill=tuple(int(dark[i]*(1-t)+mid[i]*t*0.55+dark[i]*0) for i in range(3)))
    glow=Image.new("L",(W,H),0); ImageDraw.Draw(glow).ellipse([W/2-170,H/2-150,W/2+170,H/2+150],fill=255)
    glow=glow.filter(ImageFilter.GaussianBlur(60))
    bg=Image.composite(Image.new("RGB",(W,H),mid),bg,glow.point(lambda v:int(v*0.75)))
    a=ic.split()[3]
    tint=Image.new("RGBA",ic.size,light+(255,)); tint.putalpha(a)
    shadow=Image.new("RGBA",ic.size,(0,0,0,255)); shadow.putalpha(a.filter(ImageFilter.GaussianBlur(8)))
    halo=Image.new("RGBA",ic.size,mid+(255,)); halo.putalpha(a.filter(ImageFilter.GaussianBlur(14)))
    canvas=bg.convert("RGBA")
    ox,oy=(W-300)//2,(H-300)//2
    canvas.alpha_composite(halo,(ox,oy)); canvas.alpha_composite(shadow,(ox+6,oy+8)); canvas.alpha_composite(tint,(ox,oy))
    vig=Image.new("L",(W,H),0); ImageDraw.Draw(vig).rectangle([0,0,W,H],fill=255); ImageDraw.Draw(vig).ellipse([-80,-80,W+80,H+80],fill=0)
    vig=vig.filter(ImageFilter.GaussianBlur(50))
    canvas=Image.composite(Image.new("RGBA",(W,H),(0,0,0,255)),canvas,vig.point(lambda v:int(v*0.7)))
    canvas.convert("RGB").save(f"{OUT}/{cid}.png",optimize=True)
print(len(cards))
