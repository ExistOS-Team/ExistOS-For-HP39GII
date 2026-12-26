"""Read rendered catalogue content with the linked version's real accessors.
Old 16-byte rows are immutable ROM; R11 uses stable 8-byte identities plus
bounded, caller-owned full UTF-8 text. Neither representation is the oracle."""
import struct
from calc import TEXT
def cstr(c,p,cap=128):return bytes(c.u.mem_read(p,cap)).split(b'\0')[0].decode()
def has_r11(c):return any(k.startswith('_Z17calcCatalogRecipe') for k in c.sym)
def find(c,key):return next(v for k,v in c.sym.items() if k.startswith(key))
def zh_name(c,i):
    if has_r11(c):return cstr(c,c.call(find(c,'_Z16calcCatalogShort'),i,1,TEXT+1536))
    return cstr(c,c.call(c.sym['_Z13calcCatalogZhi'],i))
def row(c,i):
    ptr=c.call(c.sym['_Z14calcCatalogGeti'],i)
    if not ptr:return None
    if has_r11(c):
        name,cat,back,freq,flags=struct.unpack('<I4B',c.u.mem_read(ptr,8))
        tmpl=cstr(c,c.call(find(c,'_Z17calcCatalogRecipe'),i,TEXT+1536))
        hint=cstr(c,c.call(find(c,'_Z16calcCatalogShort'),i,0,TEXT+1536))
        return cstr(c,name),tmpl,hint,cat,back,freq,flags
    name,tmpl,hint,cat,back,freq,flags=struct.unpack('<III4B',c.u.mem_read(ptr,16))
    return cstr(c,name),cstr(c,tmpl),cstr(c,hint),cat,back,freq,flags
def rows(c):
    out=[]
    for i in range(1024):
        r=row(c,i)
        if not r: return out
        out.append(r)
    raise ValueError('unterminated catalogue inventory')
