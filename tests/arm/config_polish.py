"""Config rollback contract: actual System loader/saver with private in-memory files."""
import argparse, json
from pathlib import Path
from config_recovery_r8 import Desktop, FaultVolume, PRIMARY, BACKUP, call
def main(elf):
    # A legacy object containing only a valid language remains supported.
    for doc, expected in [(b'{"language":0}',(0,62)),(b'{"language":1}',(1,62)),
                          (b'{"language":true}',(1,77)), (b'{"language":"1"}',(1,77)),
                          (b'{"nested":{"language":0}}',(1,77)),
                          (b'{"ignored":["language",0]}',(1,77)),
                          (b'{"language":0,"language":1}',(1,77))]:
        fs=FaultVolume({PRIMARY:doc, BACKUP:b'{"power_save":"S","language":1,"contrast":77}'})
        d=Desktop(elf,fs)
        assert (int(d.u.mem_read(d.sym['ui_language_zh'],1)[0]),call(d,'config_get_contrast'))==expected,doc
        assert not fs.write_targets
    # Explicitly choosing the on-screen fallback setting overrides ONLY that
    # field when newer durable preferences become readable after boot.
    for key in ['calc_natural','calc_auto_solve']:
        def enc(gen,nat,solve):
            return json.dumps(dict(generation=gen,power_save='S',enable_charge=False,
                enable_mem_swap=False,contrast=97,language=1,calc_natural=nat,calc_auto_solve=solve)).encode()
        initial={PRIMARY:enc(0xfffffffe,True,False),BACKUP:enc(0xfffffffd,False,True)}
        fs=FaultVolume(initial,{PRIMARY:'read'});d=Desktop(elf,fs)
        visible=call(d,'config_get_'+key)
        call(d,'config_set_'+key,visible);call(d,'config_save')
        assert not fs.write_targets and fs.files==initial
        fs.faults.clear();call(d,'config_save')
        assert fs.write_targets==[BACKUP] and fs.files[PRIMARY]==initial[PRIMARY]
        again=Desktop(elf,FaultVolume(fs.files))
        assert call(again,'config_get_calc_natural')==int(key!='calc_natural')
        assert call(again,'config_get_calc_auto_solve')==int(key=='calc_auto_solve')
        assert call(again,'config_get_contrast')==97 and int(again.u.mem_read(again.sym['ui_language_zh'],1)[0])==1
    base=dict(generation=0xfffffffe,language=1,power_save='L',enable_charge=False,enable_mem_swap=False,
              auto_start=1,contrast=110,auto_off_min=15,calc_deg=False,calc_approx=False,calc_pretty=False,
              calc_digits=13,calc_scientific=False,calc_alpha_once=True,calc_auto_solve=False)
    fs=FaultVolume({PRIMARY:json.dumps(base,separators=(',',':')).encode()})
    d=Desktop(elf,fs);call(d,'config_set_calc_natural',1);call(d,'config_save')
    encoded=fs.files[BACKUP];assert len(encoded)+1+24<=384
    assert json.loads(encoded)=={**base,'generation':0xffffffff,'calc_natural':True}
    print('PASS 7 language records, 2 same-value recovery merges; longest packed config',len(encoded),'bytes plus NUL,',383-len(encoded),'bytes old-reader headroom')
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('elf',type=Path);main(a.parse_args().elf)
