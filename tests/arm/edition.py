"""Capture a linked ARM UI atlas in route order (no desktop font rendering)."""
from pathlib import Path
from hashlib import sha256
import sys, struct, zlib
from keypad import run, KEYS
from fatfs import FatFs, PRIMARY, snapshot
from desktop_panel import Desktop, listing, Volume
from python_app import PythonKeys
from surface import Surface

def png(path, cells, scale=2, width=3):
    # Each raw pair is two LCD pixels, high nibble first. Nearest neighbour only.
    lut=[bytes([k//16*17])*scale+bytes([k%16*17])*scale for k in range(256)]
    def chunk(t,b):
        return struct.pack('>I',len(b))+t+b+struct.pack('>I',zlib.crc32(t+b))
    rows=[]
    w=width*264*scale
    for a in range(0,len(cells),width):
        sub=cells[a:a+width]
        for y in range(135):
            line=b''.join((b'\x80'*4*scale+b''.join(lut[x] for x in raw[(y-4)*128:(y-3)*128])+b'\x80'*4*scale)
                          for raw in sub) if 4<=y<131 else b''
            rows.append((b'\0'+line.ljust(w,b'\x80'))*scale)
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,len(rows)*scale,8,0,0,0,0))+
                     chunk(b'IDAT',zlib.compress(b''.join(rows),9))+chunk(b'IEND',b''))

def capture(elf):
    KEYS.update(ALPHA=56,VARS=24,COMMA=48)
    d=Desktop(elf, Volume({b'/':listing(31,'reverse')},{b'/File000.txt':b'HP 39gII\nField notes / optics\n'*21}))
    def panel(m,seq):
        for k in seq:
            m.append((k,d.verify(k)))
    p=[]
    panel(p,['HOME','RIGHT','SH','F2','MATH','ON ENTER','ON F3','F4','F5','SH DOWN','ENTER','F6 F6'])
    yield 'deck',p
    p=[]
    d.rtc_diag=0x10121
    d.rtc_pre=(1<<18)|(1<<19)|(8<<22)|(1<<21)|0x100
    panel(p,['HOME F6','HOME DOWN RIGHT','ALPHA','SH','F5','SH DOWN DOWN'])
    v=Surface(elf)
    v.settle()
    p.extend((k,v.tick(k)) for k in ['SH','SH F3','F1 SH'])
    v.finish()
    py=PythonKeys(elf,{'/test.py':b'print(3)'})
    p.extend((k,py.tick(k)) for k in ['DOWN ENTER ENTER F3','F6 F4','F6 VIEWS'])
    py.finish()
    yield 'keys',p
    def calc(k):
        files={PRIMARY:snapshot(19,b'a\t1\nb\t2\nL1\t[1,2,3,4,5]\nL2\t[2,4,6,8,10]\nM1\t[[1,2],[3,4]]\n')}
        f=[]
        def observe(c,key,fb):
            if key is not None:f.append(bytes(c.u.mem_read(fb,128*127)))
        run(elf,FatFs(files),k+' SH HOME' if k.endswith('SH') else k+' ON ON ON HOME',observe=observe)
        assert len(f)>=len(k.split()),k
        return k,f[len(k.split())-1]
    for name,seq in [
        ('calc',['.', '1 SLASH 3 ENTER . .', '1 SLASH 3 ENTER . . UP F4','SH', 'ALPHA','SH F6','F1','F2','F5','MATH','VARS . .','SH VIEWS']),
        ('data',['SH 4 .','SH 7 .','SH 7 . NUM .','VIEWS','SYMB','SYMB SYMB F5','SH HOME','F5 SH DOWN ENTER','SH 7 . 1 .','SH 4 . 1 .','1 F5 SH','1 SH F1']),
        ('graph',[('SYMB X X2 ENTER . . '+k) for k in ['.','PLOT . .','PLOT . . ENTER','PLOT . . 8','PLOT . . F1','PLOT . . F2','PLOT . . F3','PLOT . . F4','NUM .','NUM . NUM','NUM . SH','SH NUM']]),
        ('pickers',['SH VARS','SH VIEWS RIGHT','F1 F3','1 F5 DOWN DOWN','PLOT . . MATH','PLOT . . 7',
                    'PLOT . . SH PLOT','SYMB ENTER .','SH 7 . NUM . F2','SH 7 . NUM . F5 .','SH 4 . MATH','SH 7 . MATH']),
        ('tools',['SH F5 '+k for k in ['4','1 SH','2 RIGHT','3 F3','6 RIGHT','7 F1','7 F1 F1','7 F1 F1 F1','8 F4','8 F5 F3','9 F5','9 F3']]),
        ('lab',['SH F5 '+k for k in ['.','1','2','3','4 .','5 .','6','7','8','9','8 F5','7 1 ENTER 2']])
    ]: yield name,[calc(k) for k in seq]
    v=Surface(elf)
    v.settle()
    p=[(k, v.tick(k)) for k in ['.','F5 RIGHT','F6 PLOT','MATH','ON ON F1','ON F4']]
    v.finish()
    py=PythonKeys(elf,{'/demo.py':b'for x in range(10):\n    print(x*x)\n','/notes.py':b'print(2)'})
    p.extend((k,py.tick(k)) for k in ['.','SH','SH F4','F6 DOWN ENTER','ENTER'])
    py.tick('F5')
    py.execute()
    p.append(('run',py.tick('.')))
    py.finish()
    yield 'extras',p

if __name__=='__main__':
    elf,out=map(Path,sys.argv[1:3])
    out.mkdir(parents=True,exist_ok=True)
    frames=[]
    with (out/'frames.txt').open('w') as f:
        for name,p in capture(elf):
            print(name,flush=True)
            for n,(k,raw) in enumerate(p):
                assert len(raw)==16256
                frames.append(raw)
                print(name,n+1,sha256(raw).hexdigest(),k,file=f)
            png(out/(name+'.png'),[x for k,x in p])

    assert len(frames)==108
    png(out/'atlas.png',frames,1,6)
    print('PASS',len(frames),'actual LCD frames')

    # With the optional second ELF, replay both sides rather than editing
    # an atlas. Each pair is the optional reference on the left and the tested build on the right.
    if len(sys.argv)>3:
        old=[raw for name,p in capture(Path(sys.argv[3])) for k,raw in p]
        assert len(old)==len(frames)
        png(out/'before.png',old,1,6)
        png(out/'comparison.png',[cell for pair in zip(old,frames) for cell in pair],1,6)
        keyframes=(0,3,10,11,24,30,32,34,40,56,64,84,18,99,102,21)
        png(out/'highlights.png',[side[i] for i in keyframes for side in (old,frames)],2,4)
