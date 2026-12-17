"""Boot through UI_Task; save via linked firmware setting/flush API."""
import argparse
import json
from pathlib import Path
from boot_ui import cfg
from desktop_panel import Desktop, Volume, string
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2

PRIMARY='/existos_config.json'
BACKUP='/existos_config.bak'


class FaultVolume(Volume):
    def __init__(self, files, faults=None):
        super().__init__(files=files)
        self.faults=dict(faults or {})
        self.write_targets=[]

    def call(self,u,addr,size,data):
        op=self.functions[addr]
        h,ptr,count=(u.reg_read(r) for r in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2))
        if op=='f_open' and count==10:
            self.write_targets.append(string(u,ptr).decode())
        if op in ('f_close','f_read') and h in self.handles:
            p,_,mode=self.handles[h]
            fault=self.faults.get(p) if mode==1 else None
            if op=='f_read' and fault=='read':
                old=self.read_error
                self.read_error=p
                try:
                    return super().call(u,addr,size,data)
                finally:
                    self.read_error=old
            if op=='f_read' and fault=='short':
                u.reg_write(UC_ARM_REG_R2,count-1)
            super().call(u,addr,size,data)
            if op=='f_close' and fault=='close':
                u.reg_write(UC_ARM_REG_R0,1)  # FR_DISK_ERR
            return
        return super().call(u,addr,size,data)


def call(d,name,*args):
    return d.c.call(d.sym[name],*args)


def protected(elf, newer, fault, both=False, reproduce=False):
    older=BACKUP if newer==PRIMARY else PRIMARY
    initial={older:cfg(41,'S',52),newer:cfg(42,'L',87)}
    fs=FaultVolume(initial,{newer:fault,**({older:'read'} if both else {})})
    d=Desktop(elf,fs)
    assert fs.files==initial and not fs.write_targets and not fs.handles
    if not both:
        assert call(d,'config_get_contrast')==52 and d.power_modes[-1]==1
    call(d,'config_set_contrast',73)
    call(d,'config_save')
    if reproduce:
        assert fs.write_targets==[newer] and fs.files[newer]!=initial[newer]
        print('REPRO old overwrites unread newer slot',newer,fault)
        return
    assert not fs.write_targets and fs.files==initial and not fs.handles
    fs.faults.clear()
    call(d,'config_save')
    assert fs.write_targets==[older] and fs.files[newer]==initial[newer]
    first=json.loads(fs.files[older])
    assert (first['generation'],first['power_save'],first['contrast'])==(43,'L',73),first
    assert call(d,'config_get_contrast')==73
    first_raw=fs.files[older]
    call(d,'config_set_auto_off_min',15)
    call(d,'config_save')
    assert fs.write_targets==[older,newer] and fs.files[older]==first_raw
    next_config=json.loads(fs.files[newer])
    assert (next_config['generation'],next_config['power_save'],next_config['contrast'],next_config['auto_off_min'])==(44,'L',73,15),next_config
    assert not fs.handles
    print('PASS',newer,fault,'both unavailable' if both else 'temporary fallback')


def definitive(elf, broken):
    initial={BACKUP:cfg(60,'L',87)}
    if broken: initial[PRIMARY]=b'{'
    fs=FaultVolume(initial)
    d=Desktop(elf,fs)
    assert fs.files==initial and not fs.write_targets and d.power_modes[-1]==2
    call(d,'config_set_contrast',76)
    call(d,'config_save')
    assert fs.write_targets==[PRIMARY] and fs.files[BACKUP]==initial[BACKUP]
    got=json.loads(fs.files[PRIMARY])
    assert (got['generation'],got['power_save'],got['contrast'])==(61,'L',76),got
    print('PASS', 'malformed' if broken else 'missing')


def mixed_display(elf):
    source=json.loads(cfg(0xffffffff,'L',101))
    source.update(calc_digits=12,calc_scientific=True,calc_deg=True,auto_off_min=10)
    newest=json.dumps(source).encode()
    initial={BACKUP:cfg(0xfffffffe,'S',65),PRIMARY:newest}
    fs=FaultVolume(initial,{PRIMARY:'read'})
    d=Desktop(elf,fs)
    assert call(d,'config_get_calc_scientific')==0
    # Change only Digits. Sci, DEG and contrast came from inaccessible disk.
    call(d,'config_set_calc_display',6,0)
    call(d,'config_save')
    assert not fs.write_targets and fs.files==initial
    fs.faults.clear()
    call(d,'config_save')
    assert fs.write_targets==[BACKUP] and fs.files[PRIMARY]==newest
    got=json.loads(fs.files[BACKUP])
    assert got['generation']==0 and got['calc_digits']==6 and got['calc_scientific'] and got['calc_deg']
    assert got['contrast']==101 and got['power_save']=='L'
    print('PASS independent display fields, preserved contrast, and generation wrap')


def legacy_tmp(elf):
    tmp='/existos_config.tmp'
    initial={tmp:cfg(8,'L',87)}
    fs=FaultVolume(initial,{tmp:'close'})
    d=Desktop(elf,fs)
    call(d,'config_set_contrast',76)
    call(d,'config_save')
    assert not fs.write_targets and fs.files==initial
    fs.faults.clear()
    call(d,'config_save')
    got=json.loads(fs.files[PRIMARY])
    assert fs.write_targets==[PRIMARY] and fs.files[tmp]==initial[tmp]
    assert (got['generation'],got['power_save'],got['contrast'])==(9,'L',76),got
    print('PASS legacy temp survives and is merged only after readable')


def settings_exit(elf):
    initial={PRIMARY:cfg(8,'L',101),BACKUP:cfg(7,'S',65)}
    fs=FaultVolume(initial,{PRIMARY:'read'})
    d=Desktop(elf,fs)
    d.verify('F5 RIGHT HOME')
    assert fs.files==initial and not fs.write_targets and d.power_modes[-1]==2
    fs.faults.clear()
    d.verify('F5 HOME')
    assert fs.write_targets==[BACKUP] and fs.files[PRIMARY]==initial[PRIMARY]
    got=json.loads(fs.files[BACKUP])
    assert (got['generation'],got['power_save'],got['contrast'])==(9,'L',101),got
    print('PASS actual Settings keypath blocks and later preserves contrast 101')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--reproduce-old',action='store_true')
    a=p.parse_args()
    if a.reproduce_old:
        protected(a.elf,BACKUP,'read',reproduce=True)
    else:
        for slot in (PRIMARY,BACKUP):
            for fault in ('read','short','close'):
                protected(a.elf,slot,fault)
        protected(a.elf,BACKUP,'read',both=True)
        definitive(a.elf,False)
        definitive(a.elf,True)
        mixed_display(a.elf)
        legacy_tmp(a.elf)
        settings_exit(a.elf)
