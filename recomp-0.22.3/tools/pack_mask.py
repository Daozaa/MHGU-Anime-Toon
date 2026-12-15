"""Build a linear RGB material weight map for Anime Toon v8.6."""
import argparse
from pathlib import Path
import struct
from PIL import Image


def level(pixels):
    w,h=pixels.size
    pitch=(w*4+63)//64
    shift=min(4,((h+7)//8-1).bit_length())
    size=pitch*((h+(8<<shift)-1)//(8<<shift))*(512<<shift)
    raw=bytearray(size)
    src=pixels.tobytes()
    for y in range(h):
        gob=y//8
        row=((gob>>shift)*pitch)*(512<<shift)+(gob&((1<<shift)-1))*512
        row+=((y&7)>>1)*64+(y&1)*16
        for bx in range(0,w*4,16):
            start=y*w*4+bx
            dest=row+(bx//64)*(512<<shift)+((bx&63)>>5)*256+((bx&16)>>4)*32
            n=min(w*4,16)
            raw[dest:dest+n]=src[start:start+n]
    return bytes(raw)

def encode(mask,limit=512):
    w,h=mask.size
    if any(i<16 or i>8192 or i&(i-1) for i in (w,h)):
        raise ValueError("Width and height must each be a power of two between 16 and 8192")
    while max(w,h)>limit:
        w,h=w//2,h//2
    if min(w,h)<16:
        raise ValueError("Increase --limit or use a less extreme aspect ratio")
    # Ignore alpha. Filter each channel as a weight in linear space.
    base=mask.convert("RGB").resize((w,h),Image.Resampling.BOX)
    chunks=[]
    for i in range(max(w,h).bit_length()):
        img=base.resize((max(1,w>>i),max(1,h>>i)),Image.Resampling.BOX)
        chunks.append(level(img.convert("RGBA")))
    data=b"".join(chunks)
    return struct.pack("<4s4I",b"ATM1",w,h,len(chunks),len(data))+data

def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("png",type=Path)
    cli.add_argument("out",type=Path)
    cli.add_argument("--limit",type=int,choices=(128,256,512,1024),default=512)
    args=cli.parse_args()
    if args.out.suffix.lower()!=".atm" or args.png.resolve()==args.out.resolve():
        cli.error("Specify a separate .atm output path")
    with Image.open(args.png) as image:
        data=encode(image,args.limit)
    args.out.parent.mkdir(parents=True,exist_ok=True)
    args.out.write_bytes(data)
    print(args.out,struct.unpack_from("<4I",data,4))

if __name__=="__main__":
    main()
