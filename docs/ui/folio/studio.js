// Only documented UI paths; calculation, file deletion, RTC writes and USB are not simulated.
let note='',view=0,zoom=3,showRef=0,origin=0;
function go(n){s.sc=n;s.ed=false;s.sh=false;s.open=false;s.down=-1;s.alert=false;s.m=-1;s.first=0;note=''}
function reference(name,from=0){go(15);s.route=name;s.from=from}
function startLab(j){
 if(j===0){go(13);s.units=0;return}
 reference(labs[j],1)
}
function openDigit(k){
 switch(k){
 case 0:reference('Keys');break;
 case 1:go(4);s.history=-1;break;
 case 2:go(12);s.scratch=false;break;
 case 3:go(9);s.trace=false;break;
 case 4:go(1);s.lab=0;break;
 default:s.lab=[0,2,6,7,8][k-5];startLab(s.lab)
 }
}
function softDeck(i){
 if(i===0)go(0);
 else if(i===1)go(10);
 else if(i===4)go(3);
 else reference(deck[i])
}
function step(k){
 const dx=+(k==='Right')-(k==='Left'),dy=+(k==='Down')-(k==='Up'),n=/^\d$/.test(k)?Number(k):-1;
 const fn=/^F[1-6]$/.test(k)?+k[1]-1:-1,yes=k==='Enter'||fn===4,no=k==='Esc'||fn===5;
 const sh=s.sh;note='';s.open=false;s.down=-1;
 if(k==='Home'){go(0);s.app=0;return}
 if(k==='Apps'){go(4);s.history=-1;return}
 if(k==='Shift'&&[0,3,4,5,8].includes(s.sc)){s.sh=!s.sh;return}
 s.sh=false;
 if(s.sc===9&&(k==='Num'||k==='Enter')){s.trace=!s.trace;return}
 if(k==='Symb'&&s.sc===12){s.scratch=true;return}
 if(k==='Num'&&s.sc===7){s.detail=!s.detail;return}
 if(['Symb','Plot','Num'].includes(k)){go({Symb:5,Plot:8,Num:7}[k]);s.detail=false;return}
 switch(s.sc){
 case 0:
  if(dx||dy)s.app=3*clamp(Math.floor(s.app/3)+dy,0,1)+clamp(s.app%3+dx,0,2);
  else if(n>=0)openDigit(n);
  else if(fn>=0)softDeck(fn);
  else if(k==='Enter'){
   if([0,3,4].includes(s.app))openDigit([1,-1,-1,3,2][s.app]);
   else softDeck(s.app===5?4:s.app)
  }else break;return;
 case 1:
  if(dx||dy||[0,1].includes(fn))s.lab=cyc(s.lab+dx+3*dy+(fn===1?1:fn===0?-1:0),9);
  else if(yes||n>=1||fn===2){s.lab=n>=1?n-1:fn===2?6:s.lab;startLab(s.lab)}
  else if(fn===3)reference('Keys',1);
  else if(no){go(4);s.history=-1}
  else break;return;
 case 2:
  if(dx||dy)s.pad=cyc(s.pad+dx+dy*(s.code?3:6),s.code?15:30);
  else if([2,3].includes(fn)){s.code=fn===3;s.pad=0}
  else if(yes||no){
   if(yes)s.buf=(s.buf+(s.code?values[s.pad]:chars[s.pad])).slice(-37);
   go(12);s.scratch=true
  }else break;return;
 case 3:
  if(s.ed){
   if(yes||no)s.ed=false;
   else if(dx||fn===2||fn===3)s.seg=cyc(s.seg+(dx|| (fn===2?-1:1)),3);
   else if(dy||fn===0||fn===1)s.hh[s.seg]=cyc(s.hh[s.seg]+(-dy||(fn===0?-1:1)),s.seg?60:24);
   else break
  }else if(fn>=0)softDeck(fn);
  else if(k==='Esc')go(0);
  else if(dy){s.set=clamp(s.set+dy*(sh?5:1),-1,5);s.scroll=clamp(s.scroll,s.set-4,s.set)}
  else if(dx||k==='Enter'){
   let i=s.set,inc=dx||1;
   if(i===4){s.ed=true;s.seg=0}
   else if(i===5)note='USB 充电只读，样张不会切换它。';
   else if(i===-1)s.pwr=cyc(s.pwr+inc,3);
   else s.val[i]=i===0?clamp(s.val[i]+inc,20,110):cyc(s.val[i]+inc,i===1?4:2)
  }else break;return;
 case 4:
  if(s.history>=0){
   if(dy){s.history=sh?(dy<0?0:2):clamp(s.history+dy,0,3);if(s.history===3)s.history=-1}
   else if(no||fn===0||fn===1){
    if(fn===0||fn===1)s.draft=(fn===0?['1/3','5^2','2+3']:['1/3','25','5'])[s.history];
    s.caret=s.draft.length;s.history=-1
   }else break
  }else if(dy<0)s.history=2;
  else if(fn===0&&!sh){go(14);s.tpl=0}
  else if(sh&&fn===4)openDigit(4);
  else if(fn===5&&!sh)go(8);
  else if(fn===4)reference('Menu',4);
  else if(k==='Esc')go(0);
  else if(!edit(k,'draft',38))break;
  return;
 case 5:
  if(s.ed){
   if(no||yes){
    if(yes){s.fx[s.sym]=s.entry;if(!s.entry)s.checked[s.sym]=false}
    s.ed=false
   }else if(fn===0){s.entry='';s.caret=0}
   else if(!edit(fn===2?'y':fn===3?'=':k,'entry',80))break
  }else if(dy)s.sym=cyc(s.sym+dy,4);
  else if(fn===1&&s.fx[s.sym])s.checked[s.sym]=!s.checked[s.sym];
  else if(fn===0||k==='Enter'||n>=0){s.ed=true;s.entry=n<0?s.fx[s.sym]:k;s.caret=s.entry.length}
  else if(fn===4)go(8);
  else if(no)go(4);
  else break;return;
 case 6:
  if(dx||dy)s.mat=clamp(Math.floor(s.mat/3)+dy,0,2)*3+clamp(s.mat%3+dx,0,2);
  else if(no)go(4);
  else break;return;
 case 7:
  if(dy||fn===0||fn===1)s.table=Number((s.table+(dy||(fn===0?-6:6))*steps[s.delta]).toPrecision(12));
  else if(dx||fn===3)s.delta=cyc(s.delta+(dx||1),6);
  else if(fn===2)s.table=0;
  else if(no&&s.detail)s.detail=false;
  else if(no||k==='Enter')go(8);
  else break;return;
 case 8:
  if(s.m>=0){
   if(dy){s.m=cyc(s.m+dy,9);s.first=clamp(s.first,s.m-5,s.m)}
   else if(no)s.m=-1;
   else if(yes||n>0){
    if(n>0)s.m=n-1;s.first=clamp(s.first,s.m-5,s.m);
    if(s.m===7)go(7);
    else if(s.m===6)reference('Window',8);
    else note='已定位到 '+plotItems[s.m]+'。这里只演示菜单，未调用求解器。'
   }else break;
  }else if(k==='Math'||(sh&&fn===3)){s.m=0;s.first=0}
  else if(dx)s.plot=clamp(s.plot+dx*(sh?10:1),-29,28);
  else if(fn===4)go(5);
  else if(no)go(4);
  else break;return;
 case 9:
  if(fn===4)s.trace=!s.trace;
  else if(no){if(s.trace)s.trace=false;else go(0)}
  else break;return;
 case 10:
  if(s.alert){if(no||yes){s.alert=false;if(yes)note='仅演示确认交互，未删除任何文件。'}else break}
  else if(dy)s.file=clamp(s.file+dy,0,30);
  else if(n===0||n===9)s.file=n===0?0:30;
  else if(k==='Backspace')s.alert=true;
  else if(fn>=0)softDeck(fn);
  else if(k==='Esc')go(0);
  else break;return;
 case 11:
  if(dx||dy)s.kind=cyc(s.kind+(dx||dy),4);
  else if(yes&&s.kind===0){go(5);s.sym=3;s.ed=true;s.entry='';s.caret=0}
  else if(s.kind===3&&yes){go(10);note='已退出确认，未删除任何数据。'}
  else if(no)go(0);
  else break;return;
 case 12:
  if(s.scratch){
   if(fn===2||fn===3){go(2);s.code=fn===3;s.pad=0}
   else if(no)s.scratch=false;
   else if(k==='Backspace')s.buf=s.buf.slice(0,-1);
   else break
  }else if(dy)s.py=clamp(s.py+dy,0,2);
  else if(no)go(0);
  else if(k==='Enter')reference('Source',12);
  else break;return;
 case 13:
  if(dy)s.units=1-s.units;
  else if(fn===2)s.flip=!s.flip;
  else if(no)go(1);
  else if(yes){go(4);s.history=-1;s.draft=s.flip?'1':'3.2808398950131';s.caret=s.draft.length}
  else break;return;
 case 14:
  if(dx||dy)s.tpl=cyc(s.tpl+dx+2*dy,10);
  else if(no||n>=0||yes){
   if(!no){s.draft=templates[n>=0?(n+9)%10:s.tpl];s.caret=s.draft.indexOf('(')+1}
   go(4);s.history=-1
  }else break;return;
 case 15:
  if(s.route==='Menu'&&n===0)openDigit(4);
  else if(s.route==='Matrices'&&(yes||n===1||fn===0)){go(6);s.mat=0}
  else if(s.route==='Source'&&k==='Enter'){go(12);s.scratch=true}
  else if(['Term','Sys','Info'].includes(s.route)&&fn>=0)softDeck(fn);
  else if(no)go(s.from);
  else break;return
 }
 note='这个键不在本页的演示范围内。按 HOME 回桌面。'
}
function edit(k,field,limit){
 let v=s[field],j=s.caret;
 if(k==='Left'||k==='Right')s.caret=clamp(j+(k==='Left'?-1:1),0,v.length);
 else if(k==='Backspace'){if(j>0){s[field]=v.slice(0,j-1)+v.slice(j);s.caret--}}
 else if(/^[0-9+\-*/().,=^xy]$/.test(k)&&v.length<limit){s[field]=v.slice(0,j)+k+v.slice(j);s.caret++}
 else return false;
 return true
}const $=id=>document.getElementById(id);
function el(tag,host,t){const e=document.createElement(tag);host.appendChild(e);if(t!=null)e.textContent=t;return e}
function btn(host,t,action){let b=el('button',host,t);b.onclick=action;return b}
function smallScreen(host){let c=el('canvas',host);c.width=256;c.height=127;return c}
const oldNames=['Apps / Calc','Files / File001','Set / Clock','Set / 分钟','Symb / f2','Symb / 编辑','Plot / Maximum','NUM / 首行','Calc / 历史','CAS / factor','Matrix / R2 C2','Lab / Lists','Python / 文件','Python / 冒号','3D / 曲面','3D / 追踪','Plot / 追踪','Plot / 6','Plot / 7','Plot / 7 → 6'];
const oldNotes=['旧版的框让每个入口都成立，但反色和数字键标一起抢眼。准线保留两块大卡的实体感，四个工具共享边界。','文件名和大小已经构成列，不再给每行加框。用左侧短线带动眼睛横读。','数值靠右对齐，选 Clock 不等于正在调时。','编辑时，焦点从一整行收束到两位数。数字和冒号不跳动。','勾表示参与绘图，短线表示下一次按键会改的槽位。不要让两者同时反色。','原位编辑保留另外三个槽；只有编辑框和插入光标有深色边。','对话框只有一条边，底图不再露出被切断的坐标或图例。','列间线和隔行灰保留，避免破坏已有半字节快速搬行。','不恢复旧历史卡的黑边。历史的单位是算式和结果，不是六行分别着色的文本。','十个模板共用一个弹窗，在两列之间留一道细线。','一副方括号给出整体边界，格框只给当前值。','主名和公式片段成对排列。纵横线不在交点叠黑，避免九个盒子争抢焦点。','列表不需要卡片。当前文件有短线，未选条目只靠固定列距。','五道浅色键床，按键之间只露短缝。冒号不必和三十个深框争夺注意。','曲面沿用 ARM 仿真渲染，不缩放、不中断网格；只替换上下栏。','轨迹点和数值来自同一张历史 ARM 原帧。','中心保留采样点，光标不挖空答案。','第六项在底端。光标尚未越过窗口，不提前翻页。','下移到 7 只推开一行。','回到 6 时，仍是 2 至 7 的窗口；旧版则跳回 1 至 6。'];
function oldDesign(i){
 let q=fresh([0,10,3,3,5,5,8,7,4,14,6,1,12,2,9,9,8,8,8,8][i]);
 if(i===3){q.ed=true;q.seg=1}
 if(i===5){q.ed=true;q.entry='x^2';q.caret=2}
 if(i===6){q.m=2;q.compareF3=true}
 if(i===15)q.trace=true;
 if(i>=17){q.m=i===18?6:5;q.first=i>17?1:0}
 return q
}
const sceneTitle=['桌面里的两种入口','九格，只有一个落点','把标点放回键位','整行到两位数字','算式和答案是一条记录','焦点和勾选分开','让方括号限定整体','数据经过第一行','看曲线，再看菜单','把画布留给曲面','文件与删除确认','空白、等待与错误','草稿与符号键盘','单位与读数','两列公式模板','快捷入口'];
const guide=[
'试按 →、↓，对比 Files 与 Python 的焦点边界。ENTER 打开，数字 0–9 直达；F1–F6 仍切换桌面页。',
'方向键在九格间循环。F1 / F2 逐项，F3 求解器，F4 键表，F5 打开，F6 回 Calc。',
'方向键选字符；F4 换代码，F3 换符号。ENTER 插入演示草稿。草稿内 F3 可再开键盘。',
'ENTER 编辑时钟，左右换段，上下改值。F5 完成，F6 退出不撤销。下移到 USB 查看只读状态。',
'上下浏览，F1 复制算式，F2 复制结果，F6 回草稿。编辑时 F1 打开模板，SHIFT 切换功能层。',
'F2 切换勾选；ENTER 原位编辑，试输入数字并移动插入点。F5 保存，ON 退出。绘图和表格用独立算例。',
'方向键在 3 × 3 样本间移动。格内右对齐，页脚保留完整值。示例只演示浏览。',
'上下滚动，左右换步长，F3 归零。再按 NUM 切换完整读数。示例函数固定为 sin(x) 和 x+3。',
'左右移动追踪点。按 MATH，再按 ↑ 或连续 ↓ 到第 7 项，回拨一格观察窗口。F6 关闭。只演示菜单定位。',
'F5 切换曲面和追踪样本。两张曲面均取自 ARM 原帧，未在浏览器中重算。F6 返回。',
'上下选文件，退格键打开确认框。F6 取消。演示数据只读，即使确认也不删除。',
'左右切换空状态、计算中、输入错误和确认。方向键在这里是样张翻页，不是设备上的状态切换。',
'SYMB 进 RAM 草稿，F3 打开符号页，F4 切换代码。示例不执行脚本。',
'上下选择输入或输出。F3 交换方向，F5 插入演示结果。以固定换算值审阅 8 × 16 点阵。',
'方向键选项，ENTER 或 F5 插入，F6 返回。模板只做文字示例，不运行 CAS。',
'此入口只预览目标页，不模拟业务操作。按 ON 返回，或 HOME 回桌面。'
];
const keysFor=[
'0 1 2 3 4 5 6 7 8 9','1 2 3 4 5 6 7 8 9','F3 F4','Shift','Shift 1 2 3 + Backspace Symb Plot Num','2 3 x ^ Backspace Plot Num','F6','Num Plot Symb','Math Shift Symb Num','F5 F6','Backspace 0 9','Left Right','Symb F3 F4 Backspace','F3 F5','0 1 2 3 4 5 6 7 8 9','Esc'];
function status(){
 const j=s.sc;
 return [
 '当前 · '+entries[s.app]+'   /   '+(s.app+1)+' of 6',
 (s.lab+1)+' · '+labs[s.lab],
 (s.code?'代码 · '+snippets[s.pad]:'符号 · '+(chars[s.pad]===' '?'space':chars[s.pad])),
 s.ed?'编辑 · '+['时','分','秒'][s.seg]+'　'+s.hh.map(pad).join(':'):'当前 · '+(optr[s.set]||'Power'),
 s.history<0?'编辑 · 草稿':'浏览 · 第 '+(s.history+1)+' 条',
 (s.ed?'编辑':'聚焦')+' · f'+(s.sym+1)+'　已勾选 '+(s.checked.map((v,i)=>v?'f'+(i+1):'').filter(Boolean).join('、')||'无'),
 'R'+(1+Math.floor(s.mat/3))+' C'+(1+s.mat%3)+' = '+(s.mat+1),
 (s.detail?'详情':'首行')+' · x = '+s.table,
 s.m<0?'Trace · f1  /  x²':'焦点 '+(s.m+1)+'　窗口 '+(s.first+1)+'–'+(s.first+6),
 s.trace?'Trace · 切片':'Orbit · 曲面',
 s.alert?'等待确认':'当前 · File'+('00'+s.file).slice(-3)+'.txt',
 ['空状态','计算中','保留输入并说明原因','破坏性操作确认'][s.kind],
 s.scratch?'RAM 草稿':'MicroPython · 演示文件',
 s.units?'输出':'输入',
 '插入 · '+templates[s.tpl],
 s.route+' · '+(s.route==='Keys'?'键表示意':'原版 ARM 静帧')
 ][j]
}
const choose=d=>{s.d=d;sync();$('lcd').focus({preventScroll:true})};
const front=[],alts=[],old=[];
directions.forEach((t,i)=>{
 front.push(btn($('direction'),t,()=>choose(i)));
 const b=btn($('compare'),'',()=>choose(i));let c=smallScreen(b);el('strong',b,t);el('p',b,explain[i]);alts.push({b,c})
});
names.slice(0,15).forEach((t,i)=>btn($('nav'),t,()=>{scene(i);$('lcd').focus({preventScroll:true})}));
oldNames.forEach((t,i)=>{let opt=el('option',$('history'),t);opt.value=i});
['Ⅰ　英文终版','Ⅱ　灰阶初版','Ⅲ　白顶栏','Ⅳ　准线提案'].forEach((t,i)=>{
 const d=el('div',$('oldGrid'));old.push(smallScreen(d));el('h3',d,t);el('small',d,i===3?'DATUM  /  MODEL':'ARM  /  GCC 10')
});
function archive(i){
 showRef=i;$('history').value=i;
 old.forEach((c,j)=>paint(c,j===3?render(oldDesign(i),3):ref(i,j),view));
 $('oldNote').textContent=oldNotes[i]
}
function scene(i){
 if(i===15)i=0;
 s=fresh(i,s.d);note='';
 if(sceneRef[i]!=null)archive(sceneRef[i]);sync()
}
let held='',before=-1;
function down(k){
 if(k===held)return;
 held=k;before=s.sc;
 if(/^F[1-6]$/.test(k))s.down=Number(k[1])-1;
 if(k==='Enter'&&s.sc===0)s.open=true;
 if(/^F[1-6]$/.test(k)||k==='Enter')sync();
 else run(k)
}
function release(k,cancel=false){
 if(held!==k)return;
 held='';s.down=-1;s.open=false;
 if(!cancel&&before===s.sc&&(/^F[1-6]$/.test(k)||k==='Enter'))run(k);
 else sync()
}
function run(k){
 let last=s.sc;
 step(k);if(s.sc!==last&&sceneRef[s.sc]!=null)archive(sceneRef[s.sc]);sync()
}
function control(host,k,t){
 const b=el('button',host,t||k);b.type='button';b.dataset.key=k;b.setAttribute('aria-label',t||k);
 b.onpointerdown=e=>{e.preventDefault();if(held)release(held,true);b.setPointerCapture(e.pointerId);down(k)};
 b.onpointerup=()=>release(k);b.onpointercancel=()=>release(k,true);
 b.onclick=e=>{if(e.detail===0)run(k)};
 return b
}
const fkeys=Array.from({length:6},(_,i)=>control($('fkeys'),'F'+(i+1)));
for(const [k,t] of [['Home','HOME'],['Up','↑'],['Apps','APPS'],['Left','←'],['Enter','ENTER'],['Right','→'],['Esc','ON'],['Down','↓'],['Backspace','⌫']])control($('directions'),k,t);
let prevScene=-1;
function sync(){
 front.forEach((b,j)=>b.setAttribute('aria-pressed',s.d===j));
 Array.from($('nav').children).forEach((b,j)=>b.setAttribute('aria-pressed',s.sc===j));
 alts.forEach(({b,c},d)=>{paint(c,render(s,d),view);b.setAttribute('aria-pressed',s.d===d)});
 if(s.sc!==prevScene){
  $('extras').textContent='';$('extras').className=s.sc===1?'many nine':[0,14].includes(s.sc)?'many':'';
  keysFor[s.sc].split(' ').forEach(k=>control($('extras'),k,k==='Esc'?'ON':k==='Backspace'?'⌫':k.toUpperCase()));
  prevScene=s.sc;
  if($('nav').children[s.sc]){
    let n=$('nav'),r=n.children[s.sc].getBoundingClientRect(),p=n.getBoundingClientRect();
    if(r.right>p.right||r.left<p.left)n.scrollLeft+=r.left-p.left-12
  }
 }
 paint($('lcd'),render(),view);
 fkeys.forEach((b,i)=>{b.textContent='';el('span',b,'F'+(i+1));b.appendChild(document.createTextNode(labels[i]||''))});
 $('sceneNo').textContent=pad(s.sc+1)+'   /   '+names[s.sc].toUpperCase()+'   •   '+directions[s.d];
 $('title').textContent=sceneTitle[s.sc];$('desc').textContent=guide[s.sc];$('active').textContent=note||status();
 $('lcd').setAttribute('aria-label',names[s.sc]+'　'+status());
}
function sizing(){
 let w=Math.floor($('bezel').clientWidth*.96),dpr=Math.max(1,Math.floor(window.devicePixelRatio||1)),r=Math.min(zoom,Math.max(1,Math.floor(w*dpr/256)/dpr));
 $('lcd').style.setProperty('--zoom',(r*256)+'px');$('ratio').textContent='实际 '+r+'×'
}
$('view').onchange=e=>{view=e.target.selectedIndex;archive(showRef);sync()};
$('zoom').onchange=e=>{zoom=e.target.selectedIndex+1;sizing()};
$('history').onchange=e=>archive(+e.target.value);
$('reset').onclick=()=>scene(s.sc);
$('save').onclick=()=>{
 let a=document.createElement('a'),c=document.createElement('canvas');c.width=256;c.height=127;paint(c,render(),0);a.href=c.toDataURL('image/png');a.download='Datum-'+String.fromCharCode(65+s.d)+'-'+names[s.sc]+'.png';a.click()
};
function mapped(e){
 const a={ArrowLeft:'Left',ArrowRight:'Right',ArrowUp:'Up',ArrowDown:'Down',Escape:'Esc',Home:'Home',Enter:'Enter',Backspace:'Backspace',Shift:'Shift',m:'Math',s:'Symb',p:'Plot',n:'Num'};
 return a[e.key]||(/^(F[1-6]|[0-9+\-*/().,=^xy])$/.test(e.key)?e.key:'')
}
window.addEventListener('keydown',e=>{
 if(e.metaKey||e.ctrlKey||e.altKey||e.target.tagName==='SELECT'||(e.target.tagName==='BUTTON'&&e.key==='Enter'&&e.target.matches(':focus-visible')))return;
 if(/^[a-dA-D]$/.test(e.key)){e.preventDefault();choose(e.key.toLowerCase().charCodeAt(0)-97);return}
 let k=mapped(e);if(!k)return;e.preventDefault();
 if(e.repeat){if(/^Arrow/.test(e.key))run(k);return}
 if(held)release(held,true);down(k)
});
window.addEventListener('keyup',e=>{let k=mapped(e);if(k&&held===k)release(k)});
window.addEventListener('blur',()=>{if(held)release(held,true)});
window.addEventListener('resize',sizing);
for(const select of document.querySelectorAll('select'))select.addEventListener('change',()=>select.blur());
archive(0);sync();sizing();
