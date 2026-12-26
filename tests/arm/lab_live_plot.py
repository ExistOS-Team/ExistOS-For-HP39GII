"""Book/plot source round-trip using actual ARM keys, LCD submissions and
read-only overlay ABI inspection. No writes to real variables or hardware."""
import argparse, json, hashlib, struct
from pathlib import Path
from calc import ENGINE,TEXT,word
from fatfs import PRIMARY,snapshot
from lab_archive_gate import BookDisk
from wrap_feedback import config
from keypad import run
from edition import png
from data_overlay_review import symbol,markers
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_SP

POINTS=[(0.,1.),(1.,3.),(2.,5.),(3.,7.)]
CHANGED=[(0.,1.),(1.,3.),(2.,6.),(3.,7.)]
CHANGED2=[(0.,1.),(1.,3.),(2.,6.),(3.,8.)]
FIXTURE=b'L1\t[0,1,2,3]\nL2\t[1,3,5,7]\n'
START='X X2 PLOT . . APPS ON SH F5 F1'
ENTER='0 ENTER 1 ENTER 1 ENTER 3 ENTER 2 ENTER 5 ENTER 3 ENTER 7 ENTER'
def capture(elf,lang,groups,*,count=False,book=True,expected_vars=None):
    initial={PRIMARY:snapshot(18,FIXTURE),'/existos_config.json':config(lang,bool(lang))}
    disk=BookDisk(initial);pairs={};views={};panels={};texts={};work={};pixels={};current=[0]
    labels=[name for name,keys in groups for _ in keys.split()]
    seq=' '.join(keys for _,keys in groups)
    teardown=' HOME F5' if book else ' HOME'
    expected=len(labels);labels+=(['teardown'] if book else [])
    panel=bytearray(128*127);frames=[];drawn=[];instr=0;sent=0
    def observe(c,key,fb):
        nonlocal instr,sent
        u=c.u
        if key is None:
            def load(u,*_):current[0]=u.reg_read(UC_ARM_REG_R0)
            def projection(u,*_):
                if len(frames)<len(labels):
                    views[labels[len(frames)]]=struct.unpack('<4d',u.mem_read(u.reg_read(UC_ARM_REG_R0),32))
            for n,f in [('calc_data7Overlay4load',load),('calc_data6pixelX',projection)]:
                a=symbol(c,n);u.hook_add(UC_HOOK_CODE,f,begin=a,end=a)
            def transfer(u,*_):
                nonlocal sent
                buf,x0,y0,x1=[u.reg_read(UC_ARM_REG_R0+i) for i in range(4)];y1=c.read32(u.reg_read(UC_ARM_REG_SP))
                assert buf==fb and 0<=x0<=x1<256 and 0<=y0<=y1<127
                sent+=(x1-x0+1)*(y1-y0+1);source=u.mem_read(fb,len(panel))
                for y in range(y0,y1+1):
                    a,b=y*128+(x0>>1),y*128+(x1>>1)+1
                    if x0&1:panel[a]=(panel[a]&240)|(source[a]&15);a+=1
                    if not x1&1:b-=1;panel[b]=(panel[b]&15)|(source[b]&240)
                    panel[a:b]=source[a:b]
            callback=ENGINE+0x7f00
            u.mem_write(callback,bytes.fromhex('1eff2fe1'));u.mem_write(TEXT+56,word(callback))
            u.hook_add(UC_HOOK_CODE,transfer,begin=callback,end=callback)
            for n,off in (('_ZN10UI_Display13draw_text_rawEiihhsPKc',8),('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',12),('_ZN10UI_Display17draw_text_clippedEiiihhsPKc',12)):
                a=c.sym[n]&~1
                def hook(u,*_,offset=off):
                    p=c.read32(u.reg_read(UC_ARM_REG_SP)+offset)
                    if p:drawn.append(bytes(u.mem_read(p,96)).split(b'\0')[0].decode('utf-8','replace').lstrip('\x1f'))
                u.hook_add(UC_HOOK_CODE,hook,begin=a,end=a)
            if count:
                def arm(*_):
                    nonlocal instr
                    instr+=1
                u.hook_add(UC_HOOK_CODE,arm)
            return
        assert panel==u.mem_read(fb,len(panel)),key
        stage=labels[len(frames)];frames.append(key);panels[stage]=bytes(panel)
        texts.setdefault(stage,[]).extend(drawn);drawn.clear()
        work[stage]=work.get(stage,0)+instr;pixels[stage]=pixels.get(stage,0)+sent;instr=sent=0
        if current[0]:
            raw=bytes(u.mem_read(current[0],496));xs,ys,n,en,fit,has,rdef,table=raw[488:496]
            assert n<=24
            vals=struct.unpack_from('<'+'d'*n*2,raw)
            pairs[stage]=dict(source=xs,y=ys,n=n,enabled=bool(en),fit=bool(fit),has=bool(has),table=bool(table),points=list(zip(vals[::2],vals[1::2])),
                              line=struct.unpack_from('<4d',raw,448),original=struct.unpack_from('<4d',raw,384),r=struct.unpack_from('<d',raw,480)[0] if rdef else None)
    run(elf,disk,seq+teardown,settings=True,observe=observe)
    assert len(frames)>=expected,(frames,labels)
    if expected_vars is None:
        assert disk.files[PRIMARY]==initial[PRIMARY] and disk.committed is None
    else:
        assert disk.committed==expected_vars and disk.writes==1,(disk.committed,disk.writes)
    assert '/labxy1.dat' not in disk.files and '/labxy2.dat' not in disk.files
    return dict(pairs=pairs,views=views,text=texts,work=work,pixels=pixels,keys={n:sum(k!='.' for k in v.split()) for n,v in groups},frames={n:hashlib.sha256(f).hexdigest() for n,f in panels.items()}),panels

def body(frame):return frame[27*128:98*128]
def flow(elf,lang,base):
    if base:
        groups=[('input',START+' '+ENTER+' F5 SH F5 . .'),('pan','RIGHT . .'),
                ('edit','APPS SH F5 F1 UP UP RIGHT 6 ENTER'),('updated','F5 SH F5 . F5 . .')]
    else:
        groups=[('input',START+' '+ENTER+' PLOT . .'),('pan','RIGHT . .'),
                ('edit','VIEWS UP ENTER UP UP RIGHT 6 ENTER'),('updated','PLOT . .')]
    result,p=capture(elf,lang,groups,count=True)
    state=result['pairs'];v=result['views']
    assert state['input']['points']==POINTS and state['updated']['points']==CHANGED,state
    assert state['input']['source']==(255 if base else 254)
    assert state['updated']['source']==(255 if base else 254)
    assert markers(p['input'],v['input'],POINTS,2)>=2
    assert markers(p['updated'],v['updated'],CHANGED,1)>=1
    if not base:assert v['updated']==v['pan'],(v['updated'],v['pan'])
    assert body(p['updated'])!=body(p['pan'])
    return result,p
def stale(elf,lang):
    groups=[('input',START+' '+ENTER+' F5 SH F5 . .'),('edit','APPS SH F5 F1 UP UP RIGHT 6 ENTER'),
            ('old_graph','APPS SYMB PLOT . .')]
    r,p=capture(elf,lang,groups)
    assert r['pairs']['old_graph']['points']==POINTS
    assert r['pairs']['old_graph']==r['pairs']['input']
    assert r['views']['old_graph']==r['views']['input']
    markers(p['old_graph'],r['views']['old_graph'],POINTS,2)
    return r,p
def recovery(elf,lang):
    groups=[('input',START+' '+ENTER+' PLOT . .'),
            ('live-layer','VIEWS UP'),
            ('source-screen','ENTER'),
            ('source','UP UP RIGHT 6 ENTER PLOT . .'),
            ('frozen-layer','VIEWS SH F2'),
            ('frozen','F5 . .'),
            ('after_edit','APPS SH F5 F1 RIGHT 8 ENTER APPS SYMB PLOT . .'),
            ('linked','VIEWS SH F1 F5 . .'),
            ('partial','VIEWS ENTER 9 ENTER PLOT . .'),
            ('invalid-layer','VIEWS SH F2'),
            ('disabled','F2 F5 . .'),
            ('fixed','VIEWS F2 ENTER 1 9 ENTER PLOT . .'),
            ('outside-layer','VIEWS'),
            ('fit-window','SH F3 F5 . .'),
            ('original-window','VIEWS F3 F5 . .')]
    r,p=capture(elf,lang,groups)
    s=r['pairs'];v=r['views']
    assert s['source']['points']==CHANGED and s['source']['source']==254
    assert s['frozen']['source']==255 and s['after_edit']==s['frozen'],s
    assert s['linked']['points']==CHANGED2 and s['linked']['source']==254
    assert s['partial']['source']==254 and s['partial']['n']==0 and not s['partial']['has'] and s['partial']['r'] is None
    assert s['invalid-layer']==s['partial'],'invalid source must not freeze stale points'
    # The upper 15..31-pixel status/legend area intentionally differs:
    # explicit D! and toast. All remaining submitted LCD pixels must agree.
    changed=[y for y in range(127) if p['partial'][y*128:(y+1)*128]!=p['disabled'][y*128:(y+1)*128]]
    assert changed and all(15<=y<=31 for y in changed),('unexpected invalid-layer drawing',changed)
    assert s['fixed']['source']==254 and s['fixed']['points']==CHANGED2+[(9.,19.)]
    assert v['fixed']==v['source']==v['linked'],v
    assert v['fit-window']!=v['fixed']
    assert all(v['fit-window'][0]<=x<=v['fit-window'][1] and v['fit-window'][2]<=y<=v['fit-window'][3] for x,y in s['fixed']['points'])
    assert v['original-window']==s['fixed']['original']
    markers(p['fit-window'],v['fit-window'],s['fixed']['points'],2)
    assert any(('outside' if lang==0 else '超出视窗') in t for t in r['text']['outside-layer'])
    assert any(('ENTER: edit XY' if lang==0 else 'ENTER 改XY') in t for t in r['text']['live-layer'])
    return r,p
def lists(elf,lang):
    groups=[('snapshot','SH 7 . NUM . 2 . PLOT . .'),('snapshot-layer','VIEWS UP'),('source','ENTER . .'),
            ('copy','SH F6'),('replace_prompt','PLOT .'),('cancel','F6 .'),('again','PLOT .'),('live','F5 . .')]
    r,p=capture(elf,lang,groups)
    s=r['pairs'];t=r['text']
    assert s['snapshot']['points']==POINTS and s['snapshot']['source']==0
    assert s['source']==s['snapshot'] and s['copy']==s['snapshot']
    assert s['cancel']==s['snapshot'] and s['again']==s['snapshot']
    for prompt in ('replace_prompt','again'):
        assert (('Yes','替换')[lang] in t[prompt] and ('Cancel','取消')[lang] in t[prompt]),t[prompt]
    assert (('Back','回图')[lang] in t['source']),t['source']
    assert any('L1' in text and 'L2' in text for text in t['source']),t
    assert s['live']['source']==254 and s['live']['points']==POINTS
    return r,p

def invalid_text(elf,lang):
    groups=[('input',START+' '+ENTER+' PLOT . .'),
        ('fit-off','VIEWS UP F1 F5 . .'),
        ('invalid','VIEWS ENTER UP UP RIGHT NEG PLOT'),
        ('outside-editor','APPS SYMB PLOT . .'),
        ('repair','VIEWS ENTER BS 6 ENTER PLOT . .'),
        ('fit-on','VIEWS F1 F5 . .')]
    r,p=capture(elf,lang,groups)
    s=r['pairs']
    assert not s['fit-off']['fit']
    assert s['invalid']['source']==254 and s['invalid']['n']==0
    assert s['outside-editor']['n']==0 and not s['outside-editor']['has']
    assert s['repair']['points']==CHANGED and not s['repair']['fit']
    assert s['fit-on']['points']==CHANGED and s['fit-on']['fit']
    assert any(('Check number' if lang==0 else '请检查数值') in t for t in r['text']['invalid'])
    return r,p

def changed_lists(elf,lang):
    # Explicit list editor write is the only allowed variable change. The
    # snapshot deliberately retains the old values until the user requests
    # the live XY copy and confirms replacing the data layer.
    groups=[('snapshot','SH 7 . NUM . 2 . PLOT . .'),
        ('edit','APPS SH 7 2 . DOWN SH BS 4 F5 . APPS SYMB PLOT . .'),
        ('latest-source','VIEWS UP ENTER . .'),
        ('copy','SH F6'),('replace','PLOT . F5 . .')]
    expected=b'L1\t[0,1,2,3]\nL2\t[1,4,5,7]\n'
    r,p=capture(elf,lang,groups,expected_vars=expected)
    s=r['pairs']
    assert s['snapshot']==s['edit']==s['latest-source']==s['copy']
    assert s['replace']['source']==254 and s['replace']['points']==[(0.,1.),(1.,4.),(2.,5.),(3.,7.)]
    return r,p

def missing_list_pair(elf,lang):
    groups=[('snapshot','SH 7 . NUM . 2 . PLOT . .'),
        ('edit','APPS SH 7 2 . DOWN SH BS F5 . F5 . APPS SYMB PLOT . .'),
        ('unavailable-source','VIEWS UP ENTER . .'),
        ('returned','F6 . .')]
    expected=b'L1\t[0,1,2,3]\nL2\t[1,5,7]\n'
    r,p=capture(elf,lang,groups,book=False,expected_vars=expected)
    s=r['pairs']
    assert s['snapshot']==s['edit']==s['unavailable-source']==s['returned']
    assert any(('Source lists changed' if lang==0 else '原列表已变') in t for t in r['text']['unavailable-source'])
    return r,p

def repeated_source(elf,lang):
    groups=[('input',START+' '+ENTER+' PLOT . .'),
        ('repeat','VIEWS UP ENTER UP UP SH F1 7 ENTER'),
        ('committed','PLOT . .'),
        ('virtual-row','VIEWS ENTER PLOT . .')]
    r,p=capture(elf,lang,groups)
    s=r['pairs'];v=r['views']
    assert s['committed']['points']==POINTS+[(2.,7.)]
    assert s['virtual-row']==s['committed'],'unentered repeated Y must never become observation'
    assert v['input']==v['committed']==v['virtual-row']
    return r,p

def main(a):
    rec={}
    for l in (0,1):
        funcs=[('flow',lambda:flow(a.elf,l,a.baseline))]+([('stale',lambda:stale(a.elf,l))] if a.baseline else [('recovery',lambda:recovery(a.elf,l)),('lists',lambda:lists(a.elf,l)),('invalid_text',lambda:invalid_text(a.elf,l)),('changed_lists',lambda:changed_lists(a.elf,l)),('missing_pair',lambda:missing_list_pair(a.elf,l)),('repeated_source',lambda:repeated_source(a.elf,l))])
        for n,f in funcs:
            r,p=f();rec[f'{l}_{n}']=r
            png(a.out.with_name(a.out.stem+f'-{l}-{n}.png'),[frame for name,frame in p.items() if name not in ('teardown',)],2,3)
            print('PASS',l,n,r['keys'],flush=True)
    a.out.write_text(json.dumps({'elf':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'results':rec},ensure_ascii=False,indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--baseline',action='store_true');main(p.parse_args())
