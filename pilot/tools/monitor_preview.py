"""Offline FX30 monitor sheet, EXIF flash report or LCD tone preview. No camera I/O."""
import argparse
import json
from pathlib import Path
if __package__:
    from . import local_paths
else:
    import local_paths
import numpy as np
from PIL import Image, ImageDraw, ImageOps


def load_lut(profile):
    lut = profile.get('lut')
    if (profile.get('preview_only') is not True or profile.get('channels') != 'RGB'
            or profile.get('target') != 'sRGB transfer' or not isinstance(lut, list) or len(lut) != 3):
        raise ValueError('Expected --calibrate tone-preview.json')
    for row in lut:
        if (not isinstance(row, list) or len(row) != 256 or row[0] != 0 or row[-1] != 255
                or any(type(n) is not int for n in row) or row != sorted(row)):
            raise ValueError('Invalid LCD ramp')
    return sum(lut, [])


def fit(samples):
    # code = 8-bit drive; R/G/B = measured luminance of isolated primary ramps.
    a = np.asarray(samples, dtype=float)
    if (a.ndim != 2 or a.shape[1] != 4 or len(a) < 5 or not np.isfinite(a).all()
            or (a < 0).any() or a[0, 0] != 0 or a[-1, 0] != 255
            or (np.diff(a, axis=0) <= 0).any() or (a[:, 0] % 1).any()):
        raise ValueError('Need >=5 strictly increasing code,R,G,B rows covering 0..255')
    measured = (a[:, 1:] - a[0, 1:]) / (a[-1, 1:] - a[0, 1:])
    x = np.linspace(0, 1, 256)
    linear = np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055)**2.4)
    return np.rint([np.interp(linear, channel, a[:, 0]) for channel in measured.T]).astype('uint8')


def calibrate(args, parser):
    with args.source.open(encoding='utf-8-sig') as stream:
        if stream.readline().strip() != 'code,R,G,B':
            parser.error('expected code,R,G,B')
        lut = fit(np.loadtxt(stream, delimiter=','))
    if args.out is None:
        args.out = local_paths.experiment_dir('lcdcal', 'tone_preview')
        print(args.out)
    else:
        args.out.mkdir(parents=True, exist_ok=False)
    profile = {'target':'sRGB transfer', 'preview_only':True, 'channels':'RGB', 'lut':lut.tolist()}
    managed = args.out.absolute().is_relative_to(local_paths.LOCAL_ROOT)
    (args.out/('tone_preview.json' if managed else 'tone-preview.json')).write_text(json.dumps(profile), encoding='utf8')
    (args.out/('lcd_rgb8.bin' if managed else 'lcd-rgb8.bin')).write_bytes(lut.tobytes())
    if args.preview:
        with Image.open(args.preview) as image:
            image.convert('RGB').point(lut.flatten().tolist()).save(args.out/'corrected.png')


def flash_report(model, tag, software=None):
    fired = 'unknown'
    if model == 'ILME-FX30' and type(tag) is int and 0 <= tag <= 127 and not (tag & 32 and tag & 1):
        fired = 'yes' if tag & 1 else 'no'
    return dict(model=model, software=software, flash_tag=tag, fired_tag=fired,
                external_flash='unknown', ttl='unknown', preflash='unknown', full_frame_sync='unknown')


def report_exif(source):
    with Image.open(source) as image:
        exif = image.getexif()
        tag = exif.get_ifd(0x8769).get(0x9209, exif.get(0x9209))
        print(json.dumps(flash_report(exif.get(272), tag, exif.get(305)), indent=2))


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


def render(image,primary='16:9',secondary='9:16',mask=35,lut=None):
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
    overlay=image.point(lut) if lut else image.copy()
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
    # Shared density scale so channel intensity remains comparable.
    columns=np.arange(w)*256//w
    parade=np.zeros((256,768,3),dtype='uint8')
    counts=[]
    for c in range(3):
        values=rgb[:,:,c].astype(np.int64)
        counts.append(np.bincount(((255-values)*256+columns).ravel(),minlength=65536))
    levels=np.log1p(np.asarray(counts).reshape(3,256,256))
    for c in range(3):
        parade[:,256*c:256*(c+1),c]=np.rint(levels[c]*255/levels.max())
    hist=np.bincount(codes.ravel(),minlength=256)
    heights=np.ceil(hist*256/hist.max()).astype(int)
    bars=Image.fromarray(((np.arange(255,-1,-1)[:,None]<heights)*255).astype('uint8')).resize((768,256),Image.Resampling.NEAREST)
    sheet=Image.new('RGB',(1600,1110),'#14191d'); draw=ImageDraw.Draw(sheet)
    for item,label,left,top,area in [
        (overlay,f'GUIDES   {primary} / {secondary}',16,12,(768,490)),
        (false,'FALSE COLOR   Y8 cuts: 8 / 24 / 60 / 100 / 132 / 170 / 235',816,12,(768,490)),
        (wave,'LUMA   255 - 0',16,536,(768,256)),
        (Image.fromarray(parade),'RGB PARADE   R / G / B',16,824,(768,256)),
        (bars,'LUMA HISTOGRAM   0 - 255',816,824,(768,256))]:
        draw.text((left,top),label,fill='white')
        tile=ImageOps.contain(item,area)
        sheet.paste(tile,(left+(area[0]-tile.width)//2,top+22))
    for i,(color,band) in enumerate(zip(colors,['0-8','9-24','25-60','61-100','101-132','133-170','171-235','236-255'])):
        left=816+96*i
        draw.rectangle((left,580,left+90,695),fill=tuple(color))
        draw.text((left,705),band,fill='white')
    draw.text((816,750),'Full range Y8  /  display approximation, not IRE',fill='white')
    return sheet


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--exif', action='store_true', help='report flash metadata only, without an output path')
    mode.add_argument('--calibrate', action='store_true', help='fit a preview LUT from a code,R,G,B CSV')
    parser.add_argument('source', type=Path, help='active-image still or calibration CSV')
    parser.add_argument('out', nargs='?', type=Path, help='new PNG or new calibration directory')
    parser.add_argument('--preview', type=Path, help='sRGB sample image for --calibrate')
    parser.add_argument('--primary', help='primary guide (default: 16:9)')
    parser.add_argument('--secondary', help='secondary guide (default: 9:16)')
    parser.add_argument('--mask', type=int, help='mask opacity (default: 35)')
    args = parser.parse_args(argv)
    if args.preview and not args.calibrate:
        parser.error('--preview requires --calibrate')
    if (args.exif or args.calibrate) and any(v is not None for v in (args.primary, args.secondary, args.mask)):
        parser.error('guides and --mask apply only to monitor sheets')
    if args.exif:
        if args.out:
            parser.error('--exif does not write an output file')
        return report_exif(args.source)
    if args.calibrate:
        return calibrate(args, parser)
    if not args.out:
        parser.error('an output path is required')
    with Image.open(args.source) as src:
        sheet = render(src, args.primary or '16:9', args.secondary or '9:16',
                       35 if args.mask is None else args.mask)
    with args.out.open('xb') as output:
        sheet.save(output, format='PNG')


if __name__ == '__main__':
    main()
