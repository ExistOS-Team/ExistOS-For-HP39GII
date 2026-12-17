"""ARM Python library: scan order, warning lifetime, and cost."""
import argparse
from unicorn import UC_HOOK_CODE
from python_app import PythonKeys


def collect(elf, names, overflow=False):
    files={name:b'print('+str(i).encode()+b')\n' for i,name in enumerate(sorted(names))}
    disk={name:files[name] for name in names}
    if overflow:
        disk['/z-last.py']=b'print(999)\n'
    w=PythonKeys(elf,disk)
    ins=[0]
    def count(*_):
        ins[0]+=1
    hook=w.u.hook_add(UC_HOOK_CODE,count)
    w.u.ctl_flush_tb()
    start=w.tick('F3')
    cost=ins[0]
    w.u.hook_del(hook)
    frames=[start]
    for _ in names:
        frames.append(w.tick('DOWN'))
    frames.append(w.tick('ENTER'))
    frames.append(w.tick('F6'))
    frames.append(w.tick('F3'))
    assert not w.disk.handles and not w.disk.dirs
    w.finish()
    return frames,cost


def main(candidate, baseline=None):
    slugs=('/a%02d.py','/'+'common'*8+'-%02d.PY')
    for slug in slugs:
        names=[slug%i for i in range(24)]
        a,sorted_cost=collect(candidate,names)
        b,reverse_cost=collect(candidate,list(reversed(names)))
        assert a==b
        if baseline:
            old_a,old_sorted=collect(baseline,names)
            old_b,old_reverse=collect(baseline,list(reversed(names)))
            assert a==old_a==old_b
            print('sorted/reverse',old_sorted,sorted_cost,old_reverse,reverse_cost)
    names=[slugs[0]%i for i in range(24)]
    result,_=collect(candidate,names,True)
    assert result[-2]==result[-1], 'overflow notice was lost on return from preview'
    if baseline:
        previous,_=collect(baseline,names,True)
        assert previous[:-2]==result[:-2]
        assert previous[-2]!=previous[-1]
    print('PASS ordered library, preview return notice, rescan selection')


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('candidate')
    p.add_argument('--baseline')
    a=p.parse_args()
    main(a.candidate,a.baseline)
