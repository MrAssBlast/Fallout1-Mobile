"""Offline owned-asset decoding for the private CE UI design track.
No engine/runtime code is imported. Every input remains read-only.
"""
from pathlib import Path
import struct, hashlib

def sha(data): return hashlib.sha256(data).hexdigest()
def exact(stream,count):
    data=stream.read(count)
    if len(data)!=count: raise ValueError('Truncated resource')
    return data

class Archive:
    def __init__(self,path):
        self.path=Path(path); self.size=self.path.stat().st_size; self.entries={}
        with self.path.open('rb') as stream:
            directories=self._table(stream)
            for directory,_ in directories:
                for name,meta in self._table(stream):
                    if len(meta)!=16: raise ValueError('Unexpected DAT file record')
                    key=(directory.replace('\\','/')+'/'+name).lower().removeprefix('./')
                    if any(p in ('','..') for p in key.split('/')) or ':' in key: raise ValueError('Unsafe resource name')
                    flags,offset,length,packed=struct.unpack('>4I',meta)
                    if length>self.size or offset>self.size or offset+packed>self.size: raise ValueError('Archive bounds: '+key)
                    if key in self.entries: raise ValueError('Duplicate archive resource')
                    self.entries[key]=(flags,offset,length,packed)
            self.directory_bytes=stream.tell()
    @staticmethod
    def _table(stream):
        count,capacity,item_size,_=struct.unpack('>4I',exact(stream,16))
        if count>100000 or capacity<count or item_size>256: raise ValueError('Invalid DAT table')
        values=[]
        for _ in range(count):
            n=exact(stream,1)[0]
            name=exact(stream,n).decode('ascii')
            values.append((name,exact(stream,item_size)))
        return values
    def read(self,key):
        flags,offset,length,packed=self.entries[key]
        if length>32*1024**2 or packed>32*1024**2: raise ValueError('Selected resource budget exceeded')
        result=bytearray()
        with self.path.open('rb') as stream:
            stream.seek(offset); mode=(flags or 16)&0xf0
            if mode==32: result.extend(exact(stream,length))
            elif mode==16: result.extend(lzss(exact(stream,packed),length))
            elif mode==64:
                while len(result)<length:
                    block=struct.unpack('>H',exact(stream,2))[0]
                    size=block&0x7fff
                    if size==0: raise ValueError('Empty DAT block')
                    data=exact(stream,size)
                    result.extend(data if block&0x8000 else lzss(data,length-len(result)))
                    if len(result)>length: raise ValueError('DAT decoded size overflow')
            else: raise ValueError('Unknown DAT compression')
        if len(result)!=length: raise ValueError('DAT decoded size mismatch')
        return bytes(result)

def lzss(data,limit):
    ring=bytearray(b' '*4096);cursor=4078;offset=0;result=bytearray()
    while offset<len(data):
        flags=data[offset];offset+=1
        for bit in range(8):
            if offset==len(data): break
            if flags&(1<<bit):
                value=data[offset];offset+=1;result.append(value);ring[cursor]=value;cursor=(cursor+1)&4095
            else:
                if offset+2>len(data): raise ValueError('Truncated LZSS match')
                low,high=data[offset:offset+2];offset+=2;source=low|((high&0xf0)<<4);count=(high&15)+3
                for i in range(count):
                    value=ring[(source+i)&4095];result.append(value);ring[cursor]=value;cursor=(cursor+1)&4095
            if len(result)>limit: raise ValueError('LZSS budget exceeded')
    return bytes(result)

def frames(data):
    if len(data)<62: raise ValueError('Truncated FRM header')
    version,fps,action,count=struct.unpack_from('>IHHH',data)
    xoffsets=struct.unpack_from('>6h',data,10);yoffsets=struct.unpack_from('>6h',data,22)
    offsets=struct.unpack_from('>6I',data,34);size=struct.unpack_from('>I',data,58)[0]
    if version not in (3,4) or count<1 or count>500 or size+62>len(data): raise ValueError('Invalid FRM header')
    unique={}
    for rotation,relative in enumerate(offsets):
        if relative in unique: unique[relative]['rotations'].append(rotation); continue
        if relative>=size: raise ValueError('FRM rotation offset')
        pos=62+relative; items=[]
        for index in range(count):
            if pos+12>len(data): raise ValueError('Truncated FRM frame header')
            width,height,length,x,y=struct.unpack_from('>HHIhh',data,pos);pos+=12
            if not width or not height or width*height!=length or length>4096*4096 or pos+length>len(data): raise ValueError('Invalid FRM pixels')
            items.append({'width':width,'height':height,'pixels':data[pos:pos+length],'x_shift':x,'y_shift':y,'frame':index});pos+=length
        unique[relative]={'rotations':[rotation],'frames':items}
    return {'fps':fps,'action':action,'count':count,'x_offsets':xoffsets,'y_offsets':yoffsets,'directions':list(unique.values())}

def palette(data):
    if len(data)<768: raise ValueError('Truncated palette')
    return [(r<<2,g<<2,b<<2) if max(r,g,b)<=63 else (0,0,0) for r,g,b in zip(data[:768:3],data[1:768:3],data[2:768:3])]

def fonts(data,kind):
    glyphs=[]
    if kind=='aaf':
        if data[:4]!=b'AAFF' or len(data)<2060: raise ValueError('AAF header')
        height,spacing,word,line=struct.unpack_from('>4H',data,4)
        for code in range(256):
            width,h,offset=struct.unpack_from('>HHI',data,12+code*8)
            if width*h>65536 or 2060+offset+width*h>len(data): raise ValueError('AAF glyph bounds')
            pixels=data[2060+offset:2060+offset+width*h]
            if any(x>8 for x in pixels): raise ValueError('AAF coverage out of range')
            glyphs.append({'code':code,'width':width,'height':h,'pixels':pixels,'coverage_levels':8,'offset_y':height-h})
    else:
        count,height,spacing,_,_=struct.unpack_from('<5I',data)
        if count>256 or height>256 or len(data)<20+8*count: raise ValueError('FON header')
        word=spacing;line=0;start=20+8*count
        for code in range(count):
            width,offset=struct.unpack_from('<2I',data,20+8*code);stride=(width+7)//8
            if width>256 or start+offset+stride*height>len(data): raise ValueError('FON glyph bounds')
            raw=data[start+offset:start+offset+stride*height]
            pixels=bytes(8 if raw[y*stride+x//8]&(128>>(x%8)) else 0 for y in range(height) for x in range(width))
            glyphs.append({'code':code,'width':width,'height':height,'pixels':pixels,'coverage_levels':8,'offset_y':0})
    return {'height':height,'letter_spacing':spacing,'word_spacing':word,'line_spacing':line,'glyphs':glyphs}
