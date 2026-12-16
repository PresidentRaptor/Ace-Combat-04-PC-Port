"""Draw the project's application icon (runtime/ac4.ico).

Original artwork made for this project: a generic swept-wing jet over a
targeting reticle on a dusk sky. Nothing is taken from the game's data or
from Bandai Namco artwork.

Usage: python packaging/ac4/icon/make_icon.py runtime/ac4.ico   (needs Pillow)
"""
from PIL import Image, ImageChops, ImageDraw, ImageFilter
import math, sys
S=1024
img=Image.new('RGBA',(S,S),(0,0,0,0))
# background: rounded square, vertical dusk gradient
bg=Image.new('RGBA',(S,S))
d=ImageDraw.Draw(bg)
top=(10,22,48); mid=(28,52,96); bot=(222,112,48)
for y in range(S):
    t=y/(S-1)
    if t<0.6: a,b,u=top,mid,t/0.6
    else: a,b,u=mid,bot,(t-0.6)/0.4
    d.line([(0,y),(S,y)],fill=tuple(int(a[i]+(b[i]-a[i])*u) for i in range(3))+(255,))
mask=Image.new('L',(S,S),0)
ImageDraw.Draw(mask).rounded_rectangle([24,24,S-24,S-24],radius=190,fill=255)
img.paste(bg,(0,0),mask)
ov=Image.new('RGBA',(S,S),(0,0,0,0)); o=ImageDraw.Draw(ov)
c=S//2
# targeting reticle: ring with four gaps + tick marks
W=(235,245,255,150); r=360
for k in range(4):
    st=k*90+14; o.arc([c-r,c-r,c+r,c+r],st,st+62,fill=W,width=22)
for ang in (0,90,180,270):
    a=math.radians(ang); x1,y1=c+math.cos(a)*(r+20),c+math.sin(a)*(r+20); x2,y2=c+math.cos(a)*(r-60),c+math.sin(a)*(r-60)
    o.line([(x1,y1),(x2,y2)],fill=W,width=22)
img=Image.alpha_composite(img,ov)
# jet silhouette, nose up, banked climb (rotate 30 deg)
jet=Image.new('RGBA',(S,S),(0,0,0,0)); j=ImageDraw.Draw(jet)
half=[(0,-400),(22,-330),(38,-230),(46,-120),(60,-70),(110,-60),(330,70),(340,120),(150,110),(66,140),(70,230),(170,300),(170,335),(60,320),(38,360),(0,340)]
pts=[(c+x,c+y) for x,y in half]+[(c-x,c+y) for x,y in reversed(half[1:-1])]
j.polygon(pts,fill=(250,250,252,255))
# canopy
j.ellipse([c-18,c-310,c+18,c-210],fill=(40,70,120,255))
jet=jet.rotate(-28,resample=Image.BICUBIC,center=(c,c))
sh=Image.new('RGBA',(S,S),(0,0,0,0)); sh.putalpha(jet.getchannel('A').point(lambda v:int(v*0.55)))
sh=sh.resize((S//4,S//4)).filter(ImageFilter.GaussianBlur(4)).resize((S,S))
shadow=Image.new('RGBA',(S,S),(0,0,0,0)); shadow.paste(sh,(18,28))
img=Image.alpha_composite(img,shadow)
img=Image.alpha_composite(img,jet)
img.putalpha(ImageChops.multiply(img.getchannel('A'),mask))
sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(128,128),(256,256)]
img.resize((256,256),Image.LANCZOS).save(sys.argv[1],sizes=sizes)
