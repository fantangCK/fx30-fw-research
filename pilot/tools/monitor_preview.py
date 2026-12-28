"""Offline FX30 monitoring proof sheet for a clean active-image still, never an LCD screenshot."""
import argparse
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageOps


def guide(w, h, ratio):
    a,b = map(int, ratio.split(':'))
    if min(a,b)<=0:
        raise ValueError('Positive aspect ratio required')
    cw,ch = min(w,h*a//b),min(h,w*b//a)
    if not cw or not ch:
        raise ValueError('Aspect ratio too extreme')
    left,top=(w-cw)//2,(h-ch)//2
    return left,top,left+cw-1,top+ch-1


def density(x,y,width):
    counts=np.bincount((y.astype(np.int64)*width+x).ravel(),minlength=256*width)
    levels=np.log1p(counts.reshape(256,width))
    return np.rint(levels*255/max(levels.max(),0.001)).astype('uint8')


def render(image,primary='16:9',secondary='9:16',mask=35):
    if not 0<=mask<=100:
        raise ValueError('Mask must be 0..100')
    image=ImageOps.exif_transpose(image).convert('RGB')
    image.thumbnail((1440,960))
    w,h=image.size
    rgb=np.asarray(image,dtype=np.float32)
    # Display-referred full-range RGB approximation, not camera log or IRE.
    y=rgb @ np.array([0.2126,0.7152,0.0722],dtype=np.float32)
    codes=np.clip(np.rint(y),0,255).astype('uint8')
    boxes=[(guide(w,h,r),c) for r,c in [(primary,'white'),(secondary,'cyan')] if r!='off']
    overlay=image.copy()
    if boxes:
        matte=Image.new('L',image.size,round(255*mask/100))
        for rect,_ in boxes:
            ImageDraw.Draw(matte).rectangle(rect,fill=0)
        overlay.paste('black',(0,0,w,h),matte)
        for rect,color in boxes:
            ImageDraw.Draw(overlay).rectangle(rect,outline=color,width=2)
    colors=np.array([[68,28,130],[36,74,200],[43,165,216],[70,76,82],
                     [51,184,103],[231,143,180],[255,210,0],[230,35,32]],dtype='uint8')
    false=Image.fromarray(colors[np.searchsorted([8,24,60,100,132,170,235],codes)])
    x=np.arange(w)*768//w
    wave=Image.fromarray(density(x,255-codes,768))
    parade=np.zeros((256,768,3),dtype='uint8')
    for c in range(3):
        parade[:,256*c:256*(c+1),c]=density(x//3,255-rgb[:,:,c],256)
    cb=np.clip(np.rint(128+(rgb[:,:,2]-y)/1.8556),0,255).astype(int)
    cr=np.clip(np.rint(128+(rgb[:,:,0]-y)/1.5748),0,255).astype(int)
    scope=Image.fromarray(density(cb,255-cr,256)).convert('RGB')
    draw=ImageDraw.Draw(scope)
    draw.line((128,0,128,255),fill='#31434b'); draw.line((0,127,255,127),fill='#31434b')
    draw.ellipse((5,5,251,251),outline='#31434b')
    hist=Image.new('RGB',(256,256)); d=ImageDraw.Draw(hist)
    bins=np.log1p(np.bincount(codes.ravel(),minlength=256))
    for col,n in enumerate(bins):
        if n: d.line((col,255,col,255-int(n*250/bins.max())),fill='#8adbe4')
    sheet=Image.new('RGB',(1600,1120),'#14191d'); draw=ImageDraw.Draw(sheet)
    for item,label,left,top,area in [
        (overlay,f'GUIDES   {primary} / {secondary}',16,12,(768,490)),
        (false,'FALSE COLOR   Y8 cuts: 8 / 24 / 60 / 100 / 132 / 170 / 235',816,12,(768,490)),
        (wave,'LUMA   255 - 0',16,536,(768,256)),
        (Image.fromarray(parade),'RGB PARADE',816,536,(768,256)),
        (scope,'Cb / Cr',16,824,(768,256)),(hist,'Y8 HISTOGRAM',816,824,(768,256))]:
        draw.text((left,top),label,fill='white')
        tile=ImageOps.contain(item,area)
        sheet.paste(tile,(left+(area[0]-tile.width)//2,top+22))
    return sheet


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path); parser.add_argument('out',type=Path)
    parser.add_argument('--primary',default='16:9'); parser.add_argument('--secondary',default='9:16')
    parser.add_argument('--mask',type=int,default=35)
    args=parser.parse_args()
    with Image.open(args.source) as src:
        sheet=render(src,args.primary,args.secondary,args.mask)
    with args.out.open('xb') as output:
        sheet.save(output,format='PNG')
