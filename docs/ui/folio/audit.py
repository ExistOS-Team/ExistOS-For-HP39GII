"""Run in this folder with python3 -B audit.py, after studio.py."""
from studio import *
import io
def check(p):
    loadpage(p)
    def val(t):return p.evaluate(t)
    errors=[];p.on('pageerror',lambda e:errors.append(str(e)))
    def key(*seq):
        for k in seq:p.keyboard.press(k)
    assert val('s.app')==0 and val('s.d')==3
    p.keyboard.down('Enter')
    assert val('s.open')
    p.keyboard.up('Enter')
    assert val('s.sc')==4
    key('Home','ArrowRight','ArrowDown','a','b','c','d')
    assert val('s.app===4&&s.d===3')
    key('Enter','s','F3','ArrowRight','Enter')
    assert val("s.sc===12&&s.buf===':'")
    key('F4','ArrowDown','F5')
    assert val("s.buf===':if :'")
    key('Home','4','ArrowRight','ArrowDown')
    assert val('s.sc===1&&s.lab===4')
    key('F1','Enter','1','ArrowRight','ArrowDown')
    assert val('s.sc===6&&s.mat===4')
    key('Home','F5','Enter','ArrowRight','ArrowDown','F6')
    assert val('s.sc===3&&s.hh[1]===58&&!s.ed')
    key('ArrowDown','Enter')
    assert val("s.set===5&&note.includes('只读')")
    key('ArrowUp','ArrowUp','ArrowUp','ArrowUp','ArrowUp','ArrowRight')
    assert val('s.val[0]===63')
    key('Home','1','F1','ArrowRight','ArrowDown','Enter','3')
    assert val("s.draft==='factor(3)'")
    key('s','F2','ArrowDown','ArrowUp','Enter','ArrowLeft','3','Enter')
    assert val("s.checked[1]&&s.fx[1]==='x^32'")
    key('p','m',*['ArrowDown']*6,'ArrowUp')
    assert val('s.m===5&&s.first===1')
    key('F6','m','8','ArrowDown','n')
    assert val('s.sc===7&&s.detail&&s.table===-0.5')
    key('Home','F2','Backspace','F6')
    assert val("s.sc===10&&!s.alert&&s.file===1")
    key('Home','3','F5')
    assert val('s.trace')
    key('F6','F6')
    for i,sc in enumerate([15,4,12,9,1,13,15,15,15,15]):
        key('Home',str(i));assert val('s.sc')==sc
    key('Home')
    p.keyboard.down('F5');assert val('s.down===4');p.keyboard.up('F5')
    assert val('s.sc===3')
    p.set_viewport_size({'width':390,'height':844})
    p.locator('#nav button').first.click()
    p.locator('[data-key="Right"]').first.click()
    p.locator('[data-key="Down"]').first.click()
    assert val('s.app===4')
    p.locator('#direction button').first.click()
    assert val('s.d===0&&s.app===4')
    p.locator('#fkeys button').nth(4).click()
    assert val('s.sc===3')
    p.locator('[data-key="Enter"]').first.click()
    assert val('s.ed')
    p.locator('#history').select_option('19')
    assert val('showRef===19')
    p.locator('#view').select_option(index=1)
    assert val('view')==1
    for width in [320,375,390,460,768,1050,1440]:
        p.set_viewport_size({'width':width,'height':900})
        assert val('document.documentElement.scrollWidth<=innerWidth'),width
    result=val("""()=>{
      let count=0,invalid=[];
      function test(q,d=3){
        const a=render(q,d);
        if(a.length!==16256||issues.length)invalid.push([q.sc,d,...issues.splice(0,10)]);
        count++;
      }
      for(let i=0;i<20;i++)for(let c=0;c<3;c++)if(ref(i,c).length!==16256)throw Error('bad frame');
      for(let d=0;d<4;d++){
       for(let sc=0;sc<16;sc++)test(fresh(sc),d);
       for(let i=0;i<20;i++)test(oldDesign(i),d);
       for(let app=0;app<6;app++)for(let open of [true,false])test({...fresh(0),app,open},d);
       for(let lab=0;lab<9;lab++)test({...fresh(1),lab},d);
       for(let pad=0;pad<30;pad++){test({...fresh(2),pad},d);if(pad<15)test({...fresh(2),pad,code:true},d)}
       for(let set=-1;set<6;set++)test({...fresh(3),set,scroll:clamp(set,-1,1)},d);
       for(let seg=0;seg<3;seg++)test({...fresh(3),ed:true,seg},d);
       for(let history=-1;history<3;history++)test({...fresh(4),history,sh:true,draft:'7'.repeat(38),caret:37},d);
       for(let sym=0;sym<4;sym++)test({...fresh(5),sym,ed:true,entry:'x'.repeat(80),caret:76},d);
       for(let mat=0;mat<9;mat++)test({...fresh(6),mat},d);
       for(let delta=0;delta<6;delta++)test({...fresh(7),delta,table:-3.1415926535},d);
       for(let plot=-29;plot<=28;plot++)test({...fresh(8),plot},d);
       for(let m=0;m<9;m++)test({...fresh(8),m,first:Math.max(0,m-5)},d);
       for(let kind=0;kind<4;kind++)test({...fresh(11),kind},d);
      }
      let duplicate=0;
      for(let sc of [0,1,2,3,5,6]){
       let [key,n]=[['app',6],['lab',9],['pad',30],['set',5],null,['sym',4],['mat',9]][sc],seen=new Set();
       for(let i=0;i<n;i++){let a=render({...fresh(sc),[key]:i});let str=Array.from(a,x=>String(((x&128)?2:0)+((x&8)?1:0))).join('');if(seen.has(str))duplicate++;seen.add(str)}
      }
      function metrics(q,r,extra=[]){
       let a=render(q),one=focus,b=render(r),two=focus;
       let count=0,onebit=0,escape=0,sum=0,boxes=[one,two,...extra];
       let pix=0,wire=0;
       for(let [x,y,w,h] of boxes){pix+=(x%3+w)*h;wire+=3*(Math.floor((x+w-1)/3)-Math.floor(x/3)+1)*h}
       for(let i=0;i<32512;i++){
        let l=nib(a,i),m=nib(b,i);if(l===m)continue;count++;sum+=Math.abs(l-m);if((l<8)!==(m<8))onebit++;
        let u=i%256,v=i>>8;
        if(!boxes.some(([x,y,w,h])=>u>=x&&u<x+w&&v>=y&&v<y+h))escape++
       }
       if(escape)invalid.push(['damage',q.sc,escape]);
       return {count,onebit,sum,pix,wire}
      }
      let apps=[],lab=[],sym=[],menu=[];
      for(let i=0;i<6;i++)for(let j=0;j<6;j++){
       if(Math.abs((i/3|0)-(j/3|0))+Math.abs(i%3-j%3)!==1)continue;
       const q={...fresh(),app:i},r={...fresh(),app:j};
       let m=metrics(q,r);render(q);
       let [x,y,w,h]=deckCells[i],[a,b,c,d]=deckCells[j];
       let left=Math.floor(Math.min(x,a)/3),end=Math.max(x+w,a+c),height=Math.max(y+h,b+d)-Math.min(y,b);
       apps.push({i,j,...m,merged:(end-left*3)*height,mergedWire:(Math.ceil(end/3)-left)*3*height})
      }
      for(let i=0;i<9;i++)for(let j of [1,-1,3,-3])lab.push(metrics({...fresh(1),lab:i},{...fresh(1),lab:cyc(i+j,9)},[[0,99,256,13]]));
      for(let i=0;i<30;i++)for(let j of [1,-1,6,-6])sym.push(metrics({...fresh(2),pad:i},{...fresh(2),pad:cyc(i+j,30)}));
      for(let i=0;i<5;i++)menu.push(metrics({...fresh(8),m:i},{...fresh(8),m:i+1}));
      let ink=[];
      for(let i of [0,11,13,2,8,4]){
       let arr=[ref(i,0),ref(i,1),ref(i,2),...[0,1,2,3].map(d=>render(oldDesign(i),d))];
       ink.push(arr.map(a=>{let deep=0,nonwhite=0,sum=0;for(let k=0;k<32512;k++){let v=nib(a,k);deep+=v<8?1:0;nonwhite+=v!==15?1:0;sum+=15-v}return {deep,nonwhite,sum}}))
      }
      return {count,duplicate,invalid,apps,lab,sym,menu,ink}
    }""")
    assert not errors,errors
    print('states:',result['count'],'collision:',result['duplicate'],'bounds:',result['invalid'][:4])
    assert not result['invalid'] and not result['duplicate']
    (HERE/'verification.json').write_text(json.dumps(result,indent=1))
    for k in ('apps','lab','sym','menu'):
        a=result[k]
        print(k,len(a),'count,wire:',[(x,min(y[x] for y in a),max(y[x] for y in a),sum(y[x] for y in a)) for x in a[0] if x not in ('i','j')])
    print('ink',result['ink'][0])
if __name__=='__main__':
 with sync_playwright() as pw:
    b,p=start(pw)
    check(p)
    b.close()
