/* Datum • packed nibble buffer. Coordinates: width & height, right/bottom exclusive. */
const FONT=Object.fromEntries(Object.entries(__FONTS__).map(([h,b])=>[h,atob(b)]));
const ARCHIVE=__ARCHIVE__;
const names=['Apps','Study Lab','符号键盘','Set','Calc','Symb','Matrix','NUM','Plot','3D Plot','Files','反馈','Python','Units','CAS','快捷入口'];
const directions=['A  单卡','B  刻度盘','C  留白','D  准线'];
const explain=[
'每个入口都有自己的浅底和细边。焦点翻成白底，顶栏保留细小反色标牌。单个物件完整，密集时边线过多。',
'共用一副坐标格，用四个角标标记当前单元。纸面最干净，交叉线略像电子表格。试在符号页连续移动。',
'只在焦点落下时画两端，用空白分组。列表很安静，图标与数字之间的所属关系最弱。试切到黑白检查。',
'大入口独立成卡，小入口共用一框。短竖线指行，细框定格。标签、图标和数字不随焦点移动。'
];
const deck=['Apps','Files','Term','Sys','Set','Info'];
const entries=['Calc','Files','Term','3D Plot','Python','Set'];
const shortcuts=['Keys','Calc','Python','3D Plot','Lab','Unit','Base','Solv','Prob','Cpx'];
const labs=['Units','Constants','Base-N','Matrices','Lists','Formulas','Solver','Chance','Complex'];
const signs=['a < > b','c  h  G','0xFF','[a b]','{1,2}','f(x)','x = ?','P(X)','a + bi'];
const descriptions=['Convert and insert the numeric value','SI definitions and CODATA 2022','8, 16, 32 or 64-bit register','M1-M9 editor & MATH tools','L1-L9 editor & MATH tools','Insert a template at the cursor','Polynomials, linear systems, roots','Density, tails, ranges and quantiles','Rectangular / polar & complex ops'];
const chars="=:_'\"%[]<>#!{}\\;@~&|^/+-*(),. ";
const snippets=['print()','range()','for i ...','if ...','else:','while ...','def f()','return','input()','len()','sum()','show_data','math import','sqrt()','sin()'];
const values=['print()','range()','for i in range():','if :','else:','while :','def f():','return ','input()','len()','sum()','show_data([])','from math import *','sqrt()','sin()'];
const plotItems=['Root (f = 0)','Minimum','Maximum','Intersect','Slope dy/dx  [Trace:5 live]','Jump x  [Plot:6 / 0=zero]','Window Setup','Value Table (NUM)','Signed integral  [Plot:9]'];
const templates=['diff(,x)','int(,x)','solve(=0,x)','factor()','expand()','simplify()','limit(,x,0)','series(,x,0,5)','subst(,x=)','partfrac()'];
const optr=['LCD Contrast','Auto Off','Memory Swap','Auto Start','Clock','USB Charge'];
const sceneRef=[0,11,13,2,8,4,10,7,16,14,1,null,12,null,9,null];
const clamp=(n,l,h)=>Math.max(l,Math.min(n,h)),cyc=(i,n)=>(i+n)%n,pad=n=>String(n).padStart(2,'0');
function fresh(sc=0,d=3){
 return {sc,d,app:0,lab:4,pad:1,code:false,set:4,ed:false,seg:0,hh:[6,59,55],pwr:1,scroll:0,val:[62,2,0,0],
 history:1,draft:'',caret:0,sym:1,checked:[true,false,true,false],fx:['sin(x)','x^2','x+3',''],entry:'',mat:4,table:-1,delta:2,detail:false,
 plot:0,m:-1,first:0,trace:false,file:1,py:1,scratch:false,buf:'',action:0,kind:0,units:0,tpl:3,sh:false,down:-1,open:false,tab:-1,alert:false,route:'Keys',from:0};
}
let s=fresh(),S,mode,buf,labels,field,focus,issues=[],clicks=[],deckCells=[];
const F=15,E=14,D=13,C=12,B=11,A=10,I=1;
function pixel(x,y,g=I){
 if(x<0||x>255||y<0||y>126||!Number.isInteger(x)||!Number.isInteger(y)||!Number.isInteger(g)||g<0||g>15){issues.push([x,y,g]);return}
 const k=y*128+(x>>1);buf[k]=(x&1)?(buf[k]&240)|g:(buf[k]&15)|(g<<4)
}
function nib(a,i){return i&1?a[i>>1]&15:a[i>>1]>>4}
function box(x,y,w,h,g=I){for(let j=y;j<y+h;j++)for(let i=x;i<x+w;i++)pixel(i,j,g)}
function edge(x,y,w,h,c=I,b=F,r=0){
 if(b!==null)box(x,y,w,h,b);
 box(x+r,y,w-r*2,1,c);box(x+r,y+h-1,w-r*2,1,c);box(x,y+r,1,h-r*2,c);box(x+w-1,y+r,1,h-r*2,c);
 if(r===2)for(let a of [x+1,x+w-2])for(let z of [y+1,y+h-2])pixel(a,z,c)
}
function line(x,y,u,v,c=I){
 let a=Math.abs(x-u),b=-Math.abs(y-v),e=a+b;
 for(;;){pixel(x,y,c);if(x===u&&y===v)return;let t=e*2;if(t>=b){e+=b;x+=x<u?1:-1}if(t<=a){e+=a;y+=y<v?1:-1}}
}
function txt(x,y,t,h=8,c=I,align=0){
 t=String(t);const w=h===16?8:6;x-=Math.floor(t.length*w*align/2);
 if(x<0||x+w*t.length>256||y<0||y+h>127)issues.push(['bounds',t,x,y,w*t.length]);
 for(const ch of t){
  const q=(ch.charCodeAt(0)-32)*h;
  if(q<0||q>=95*h)issues.push(['glyph',ch]);
  for(let j=0;j<h;j++){let z=FONT[h].charCodeAt(q+j);for(let i=0;i<w;i++)if(z&(128>>i))pixel(x+i,y+j,c)}
  x+=w;
 }
}
function ref(id,col=2){
 const a=atob(ARCHIVE[id][col]),b=new Uint8Array(16256);let n=0;
 for(let j=0;j<a.length;j+=2){let g=a.charCodeAt(j),r=a.charCodeAt(j+1)+1;
 while(r--){b[n>>1]|=g<<(n&1?0:4);n++}}
 if(n!==32512)throw Error('frame length');return b;
}
function paint(canvas,packed,view=0){
 const ctx=canvas.getContext('2d',{alpha:false}),img=ctx.createImageData(256,127);
 for(let i=0;i<32512;i++){const v=nib(packed,i),g=view===1?(v<8?0:255):view===2?(v<4?0:v<8?85:v<12?170:255):17*v;
 let k=i*4;img.data[k]=img.data[k+1]=img.data[k+2]=g;img.data[k+3]=255}
 ctx.putImageData(img,0,0)
}
function badge(x,y,t){
 let w=t.length*6+5;box(x+1,y,w-2,11,I);box(x,y+1,w,9,I);txt(x+3,y+2,t,8,F);return x+w;
}
function bar(t,sub='',r='S 1.3V 06:59',pulse=''){
 let x=5;
 if(mode===0)x=badge(4,1,t)+6;
 else {txt(x,0,t,12);x+=t.length*6+7}
 if(sub){if(mode===3){box(x-3,3,1,7,B);x+=2}txt(x,3,sub,8,4);x+=sub.length*6+6}
 if(S.sh||pulse)x=badge(x,1,pulse||'SH')+3;
 if(r){if(x>251-r.length*6)issues.push(['header overlap',t,sub,r]);txt(251,3,r,8,3,2)}
 box(0,13,256,1,S.sh?I:B);
}
function soft(a,cur=-1){
 labels=a;box(0,112,256,15,E);box(0,112,256,1,S.sh?I:A);
 for(let i=0;i<6;i++){
  let l=Math.floor(256*i/6),r=Math.floor(256*(i+1)/6),x=(l+r)>>1,down=S.down===i&&a[i];
  if(!a[i])continue;
  if(a[i].length>6)issues.push(['soft',a[i]]);
  if(i<5&&a[i+1])box(r-1,115,1,9,C);
  if(down)box(l,112,r-l,15,I);
  txt(x,113,a[i],12,down?F:I,1);
  if(i===cur){
   let y=mode===2?125:112;
   if(mode===1&&!down){box(l+1,113,2,12,I);box(r-3,113,2,12,I)}
   else box(x-10,y,20,2,down?F:I)
  }
 }
}
function hint(t,err=false){
 box(0,99,256,13,E);
 if(err){badge(5,100,'!');txt(21,102,t,8,I)}
 else txt(128,102,t,8,4,1)
}
function caret(x,y,t,k){txt(x,y,t.slice(0,k),12);box(x+k*6,y+1,1,10);txt(x+k*6+2,y,t.slice(k),12)}
function row(x,y,w,h){
 focus=[x,y,w,h];if(mode!==2)box(x,y,w,h,D);
 box(x,y+2,mode===0?3:2,h-4);
 if(mode===1||mode===2)box(x+w-2,y+2,2,h-4)
}
function keycap(x,y,n){
 if(mode===2){txt(x+3,y+2,n,8,4);box(x+2,y+10,7,1,6)}
 else if(mode===1){txt(x+3,y+2,n,8,3);box(x+11,y+1,1,9,A)}
 else if(mode===3){box(x+1,y,9,11,C);box(x,y+1,11,9,C);txt(x+3,y+2,n,8,I)}
 else{edge(x,y,11,11,B,F,1);txt(x+3,y+2,n,8,3)}
}
function target(x,y,w,h,base=F,rail=true){
 focus=[x,y,w,h];
 if(mode===0){edge(x,y,w,h,I,F,1);box(x+2,y+h-2,w-4,1,6);return}
 if(mode===1){
  box(x,y,w,h,E);
  for(let [a,u] of [[x,1],[x+w-1,-1]])for(let [b,v] of [[y,1],[y+h-1,-1]]){
   for(let i=0;i<6;i++){pixel(a+i*u,b);pixel(a+i*u,b+v);pixel(a,b+i*v);pixel(a+u,b+i*v)}
  }return
 }
 if(mode===2){box(x,y,w,h,D);box(x,y+2,2,h-4);box(x+w-2,y+2,2,h-4);return}
 edge(x,y,w,h,I,D,rail?1:0);
 if(rail){const n=h<20?7:11;box(x+1,y+((h-n)>>1),2,n,I)}
}
function sheet(x,y,w,h,t,n){
 if(x>0&&y>=15)box(x-1,y-1,w+2,Math.min(h+2,113-y),F);
 edge(x,y,w,h,I,F,1);box(x+1,y+1,w-2,12,mode===0?E:F);box(x+1,y+13,w-2,1,C);
 txt(x+5,y+3,t);txt(x+w-5,y+3,n,8,4,2);
}
function rail(y,h,first,n,k,x=252){box(x,y,1,h,C);box(x-1,y+Math.round((h-Math.floor(h*n/k))*first/(k-n)),3,Math.floor(h*n/k),6)}
function icon(j,x,y){
 // 31x21 wave, layered isometric ribs, 19x14 pixel utility signs.
 if(j===0){
  box(x-15,y,31,1,9);box(x,y-10,1,21,9);
  const a=[0,-3,-6,-8,-8,-7,-5,-2,2,5,7,8,8,6,3,0];
  for(let k=0;k<15;k++)line(x-15+2*k,y+a[k],x-13+2*k,y+a[k+1]);
  box(x-1,y-1,3,3);pixel(x,y,F)
 }else if(j===3){
  let wave=[0,-3,-5,-3,0,3,5,3,0],xpos=[-14,-11,-7,-4,0,4,7,11,14];
  for(let i=0;i<5;i++)for(let k=0;k<9;k++){
    let u=x-2+xpos[k]+i,v=y+4-2*i+wave[k];
    if(i)line(u-1,v+2,u,v,(k===0||k===8)?1:5);
    if(k)line(x-2+xpos[k-1]+i,y+4-2*i+wave[k-1],u,v,i===0||i===4?1:5)
  }
 }else if(j===1){
  x-=9;y-=7;box(x,y,7,3);box(x+7,y+1,2,2);edge(x,y+2,19,12,I,F,1);box(x+1,y+4,17,1,6);box(x+1,y+5,17,1,C);
 }else if(j===2){
  edge(x-9,y-7,19,14,I,F,1);
  for(let k=0;k<2;k++){line(x-6+k,y-3,x-3+k,y);line(x-3+k,y,x-6+k,y+3)}
  box(x,y+2,6,2);
 }else if(j===4){
  const head=[0x07f0,0x0df8,0x1ff8,0x00f8,0x3ff8,0x7ff8,0x7ff0,0x7000,0x7000,0x6000,0x2000];
  for(let i=0;i<head.length;i++)for(let k=0;k<15;k++)if(head[i]&(16384>>k)){pixel(x-7+k,y-7+i,I);pixel(x+7-k,y+7-i,6)}
 }else{
  for(let [u,v] of [[-4,-4],[4,3]]){box(x-9,y+v,19,1,5);edge(x+u-2,y+v-2,5,5,I,F,1);box(x+u-1,y+v-1,3,3,3)}
 }
}
function desktop(){
 bar('Apps','0 Keys');soft(deck,0);
 const d=mode;
 if(d===1){edge(4,16,248,69,A,F);box(127,17,1,67,A);box(190,17,1,67,B);box(5,50,246,1,B)}
 if(d===2){box(128,20,1,60,C);box(8,50,111,1,C);box(137,50,111,1,C)}
 if(d===3){edge(130,17,121,67,B,F,1);box(190,20,1,61,C);box(133,50,116,1,C)}
 entries.forEach((t,j)=>{
  const large=j%3===0, col=j%3;
  let x=[4,130,193][col],y=17+(j>2?35:0),w=large?122:59,h=32;
  if(d===1){x=[5,128,191][col];w=[122,62,60][col];y=j>2?51:17;h=33}
  if(d===3&&large){x=6;w=120}
  if(d===3&&!large){x=[0,132,192][col];w=57;h=30;y=j>2?52:19}
  if(d===0||(d===3&&large))edge(x,y,w,h,B,E,1);
  if(j===S.app){target(x,y,w,h);if(S.open)box(x+1,y+1,w-2,h-2,B)}
  deckCells.push([x,y,w,h]);
  if(large){
   icon(j,x+23,y+15);
   txt(x+45,y+3,t,12);txt(x+45,y+19,j===0?'APPS / CAS':'z = f(x,y)',8,5);
   keycap(x+w-15,y+4,j===0?1:3)
  }else{
   icon(j,x+(w>>1),y+10);txt(x+(w>>1),y+20,t,8,I,1);
   if(j===4)keycap(x+w-14,y+3,2)
  }
 });
 if(d===2)box(6,88,244,1,C);
 for(let j=0;j<6;j++){
  let l=Math.floor(j*256/6),r=Math.floor((j+1)*256/6);
  keycap(l+3,93,j+4);txt(l+17,95,shortcuts[j+4]);
 }
}
function labPage(){
 bar('Study Lab','','USB 00:00');soft(['Prev','Next','Solve','Keys','Open','Calc']);
 if(mode===1){edge(2,15,251,83,A,F);for(let j=1;j<3;j++){box(1+j*84,16,1,81,B);box(3,15+j*27,249,1,B)}}
 if(mode===3){edge(3,15,250,82,B,F,1);for(let i=1;i<3;i++){box(2+i*84,18,1,76,C);for(let j=0;j<3;j++)box(8+84*j,15+i*27,72,1,C)}}
 labs.forEach((name,i)=>{
  let x=4+i%3*84,y=16+Math.floor(i/3)*27;
  let h=mode===0?25:26;if(mode===3){x+=2;y++;h=24}
  if(mode===0)edge(x,y,80,h,B,E,1);
  if(i===S.lab)target(x,y,mode===3?76:80,h);
  keycap(x+5,y+2,i+1);txt(x+46,y+4,signs[i],8,5,1);txt(x+(mode===3?38:40),y+(mode===3?11:12),name,12,I,1);
 });hint(descriptions[S.lab])
}
function symbols(){
 bar('Python','RAM only','VIEWS: help');
 let cols=S.code?3:6,w=252/cols;
 for(let j=0;j<5;j++){
  let y=16+16*j;
  if(mode===3){box(2,y,250,15,E);for(let k=1;k<cols;k++)box(1+w*k,y+3,1,9,B)}
  if(mode===1)box(2,y+15,250,1,B);
  for(let k=0;k<cols;k++){
   let i=j*cols+k,x=2+k*w;
   if(mode===0)edge(x,y,w-2,15,B,E,1);
   if(mode===1)box(x-1,y,1,15,C);
   if(i===S.pad)mode===3?target(x+1,y,w-3,15,F,false):target(x,y,w-2,15,F,false);
   let t=S.code?snippets[i]:chars[i]===' '?'space':chars[i];
   txt(x+(w>>1)-1,y+4,t,8,I,1)
  }
 }
 txt(6,101,S.code?values[S.pad]:'ENTER: insert symbol',8,4);
 soft(['','','Sym','Code','Insert','Back'],S.code?3:2)
}
function setPage(){
 const off=S.scroll, e=S.ed;
 bar('Set','',['','S ','L '][S.pwr]+'1.3V '+S.hh.slice(0,2).map(pad).join(':'));
 for(let j=0;j<5;j++){
  let y=16+j*16,i=j+off,active=i===S.set&&!e;
  if(active)row(4,y,244,15);
  txt(11,y+1,optr[i]||'Power',12);
  if(i===4){
   S.hh.forEach((n,h)=>{let x=182+h*22;if(e&&h===S.seg){edge(x,y,16,15);focus=[x,y,16,15]}
    txt(x+2,y+1,pad(n),12);if(h<2)txt(x+16,y+1,':',12,4)})
  }else if(i===2){
   edge(220,y+2,22,11,9,E,1);box(S.val[i]?233:222,y+4,7,7,S.val[i]?I:6)
  }else if(i===5){
   edge(172,y+6,7,6,4,E);edge(173,y+2,5,5,4,null,1);txt(242,y+1,'Locked OFF',12,4,2)
  }else{
   const v=i===-1?['Normal','Save','Low'][S.pwr]:[S.val[0],['Off','5m','10m','15m'][S.val[1]],'',S.val[3]?'Off':'Calc'][i];
   txt(242,y+1,v,12,I,2)
  }
 }
 rail(16,80,off+1,5,7);hint(e?'L/R: field   Up/Dn: set   ENTER: done':S.set===5?'USB Charge locked':'L/R: change    SH+Up/Dn: page');
 e?soft(['-','+','<','>','Done','Back']):soft(deck,4)
}
function calcPage(){
 bar('Calc','RAD EXACT','USB 00:00');
 const focused=S.history>=0;
 const expr=['1/3','5^2','2+3'],answers=['1/3','25','5'];
 for(let i=0;i<3;i++){
  let y=15+i*26;
  if(S.history===i)row(3,y,250,25);
  txt(9,y+2,'>',8,6);txt(21,y+1,expr[i],8,4);txt(248,y+10,'= '+answers[i],12,I,2)
 }
 edge(3,94,250,16,focused?B:I,focused?E:F,1);
 if(focused)txt(9,96,S.draft,12,5);
 else {caret(9,96,S.draft,S.caret);focus=[3,94,250,16]}
 soft(S.sh?(focused?['','','Find','','','']:['Wrap','Pair','Find','2D','Lab','Guide']):(focused?['CopyE','CopyR','','2D','Del','Edit']:['CAS','Func','F<>D','Rad','Menu','Plot']))
}
function symPage(){
 let count=S.checked.filter(Boolean).length;
 bar('Symb',S.ed?'Edit f'+(S.sym+1)+'(x) or eq':'Func f1..f4 ('+count+')','RAD');
 for(let i=0;i<4;i++){
  let y=16+i*20;
  if(!S.ed&&S.sym===i)row(4,y,248,19);
  edge(11,y+5,9,9,I,F);
  if(S.checked[i]){line(12,y+9,14,y+11);line(14,y+11,18,y+6)}
  box(25,y+7,5,5,[0,4,7,9][i]);
  txt(35,y+3,'f'+(i+1)+':',12);
  if(S.ed&&i===S.sym){
   edge(56,y+1,190,17);let k=Math.max(0,S.caret-29);
   caret(60,y+3,S.entry.slice(k,k+30),S.caret-k);focus=[56,y+1,190,17]
  }else txt(60,y+3,S.fx[i].length>30?S.fx[i].slice(0,29)+'>':S.fx[i]||'<empty>',12,S.fx[i]?I:6)
 }
 hint(S.ed?'ENTER: save   SH: wrap/pair   ON: back':'SYMB: Param    PLOT: draw    NUM: table');
 soft(S.ed?['Clr','Func','y','=','OK','Back']:['Edit','Chk','Clr','Win','Plot','Calc'])
}
function matrixPage(){
 bar('Calc','RAD EXACT','USB 00:00');
 sheet(6,15,244,96,'M1   3x3 [Raw]','SH: F1/2 -  F5 Eval');
 const x=43,y=32;
 for(let a of [-1,1]){let l=a<0?38:215;box(l,31,1,41,5);for(let yy of [31,71])box(a<0?l:l-3,yy,4,1,5)}
 for(let i=0;i<9;i++){
  let u=x+i%3*56,v=y+Math.floor(i/3)*13;
  if(i===S.mat&&!S.ed)target(u,v,54,12,F,false);
  txt(u+51,v+2,i+1,8,I,2)
 }
 box(10,96,235,1,C);
 let name='R'+(Math.floor(S.mat/3)+1)+' C'+(S.mat%3+1)+' = ';
 txt(11,99,name,8,4);
 if(S.ed){edge(70,96,168,14);caret(75,97,S.entry,S.caret)}else txt(71,99,S.mat+1,8,I);
 soft(['Row+','Col+','Raw','Ins','Save','Back'])
}
const steps=[.1,.25,.5,1,Math.PI/4,Math.PI/2],stepNames=['0.1','0.25','0.5','1','pi/4','pi/2'];
function num(v){
 let n=Number(v.toPrecision(9));
 return n===0?'0':String(n).length<13?String(n):'~'+Number(v.toPrecision(8))
}
function tablePage(){
 bar('Table','NUM:row   f3   dx='+stepNames[S.delta],'RAD');
 if(S.detail){
  txt(8,18,'Current row',12);
  [['x',S.table],['f1',Math.sin(S.table)],['f3',S.table+3]].forEach(([k,v],i)=>{txt(9,40+19*i,k,12,5);txt(245,40+19*i,''+v,12,I,2)})
  soft(['','','','','','Back']);return
 }
 box(0,14,256,14,E);box(0,27,256,1,A);
 for(let k=0;k<6;k++){
  let y=29+k*13,x=Number((S.table+k*steps[S.delta]).toPrecision(14));
  if(k===0){row(0,y,256,13)}
  else if((k+Math.round(S.table/steps[S.delta]))%2)box(0,y,256,13,E);
  [x,Math.sin(x),x+3].forEach((v,j)=>{let t=num(v);if(t.length>13)t='~'+v.toExponential(5);txt([80,166,252][j],y+2,t,8,I,2)})
 }
 for(let x of [84,170])box(x,14,1,98,A);
 for(let j=0;j<3;j++){let x=[80,166,252][j];txt(x,17,['x','f1(x)','f3(x)'][j],8,I,2);if(j)box(x-38,18,5,5,j===1?0:7)}
 soft(['PgUp','PgDn','x=0','dx<>','Plot','Back'])
}
function plotPage(){
 const pos=S.plot, tx=128+pos,ux=(tx-127.5)*13/255,uy=ux*ux,ty=Math.round(63-uy*255/13);
 const active=S.m<0;
 bar('Plot',S.compareF3?'f3 x=0.02549 y=3.025':'f1 x='+ux.toFixed(5)+' y='+uy.toFixed(5),'RAD');
 if(S.compareF3){const r=ref(6,2);buf.set(r.subarray(14*128,112*128),14*128)}
 if(!S.compareF3){for(let x=10;x<256;x+=39)for(let y=24;y<111;y+=39)pixel(x,y,C);
 box(0,63,256,1,A);box(128,14,1,98,A);
 for(let x=10;x<256;x+=19)box(x,62,1,3,A);
 let last=0;
 for(let x=0;x<256;x++){
  let y=Math.round(63-((x-127.5)*13/255)**2*255/13);
  if(y>=14){if(last>=14)line(x-1,last,x,y,0);else pixel(x,y,0)}
  last=y
 }
 }
 if(active){
  txt(3,16,'y:[-2.473,2.473]',8,5);box(4,102,5,5,0);txt(12,101,'f1=x^2',8,4);txt(252,101,'x:[-6.5,6.5]',8,5,2);
  box(tx-3,ty-3,7,7,F);edge(tx-3,ty-3,7,7,I,null,2);pixel(tx,ty,0);
  soft(S.sh?['','','','Math','','']:['Trace','Z+','Z-','Auto','Symb','Back'],0);
 }else{
  sheet(28,15,200,96,S.compareF3?'Plot Analysis (f3)':'Plot Analysis (f1)','1-9 / OK');
  for(let i=0;i<6;i++){
   let j=S.first+i,y=31+13*i;
   if(S.m===j)row(32,y,187,12);
   txt(38,y+2,j+1,8,5);txt(51,y+2,plotItems[j],8)
  }
  rail(31,77,S.first,6,9,223);
  soft(['Copy X','Copy Y','CopyXY','','OK','Close'])
 }
}
function surfacePage(){
 let raw=ref(S.trace?15:14);
 buf.set(raw.subarray(14*128,112*128),14*128);
 bar('3D','z=sin(x)*cos(y)','RAD');soft(['Edit','Demo','Shade','Range',S.trace?'Orbit':'Trace',S.trace?'Back':'Home'])
}
function filesPage(){
 bar('Files');box(0,14,256,14,E);txt(5,17,'/');txt(250,17,'MATH:Find  31 items',8,4,2);
 let start=clamp(S.file-4,0,26);
 for(let j=0;j<5;j++){
  const i=start+j,y=29+j*16;
  if(i===S.file&&!S.alert)row(4,y,244,15);
  edge(10,y+3,8,10,6,null,1);box(14,y+5,3,1,6);
  txt(24,y+1,'File'+('00'+i).slice(-3)+'.txt',12);txt(244,y+3,i**3+'B',8,4,2)
 }
 rail(29,80,start,5,31);soft(deck,1);
 if(S.alert){box(0,28,256,84,F);confirmPage('File'+('00'+S.file).slice(-3)+'.txt')}
}
function confirmPage(file){
 sheet(16,31,224,74,'Delete file','Confirm');txt(26,52,file,12);txt(26,74,'This cannot be undone.',8,4);soft(['','','','','Delete','Cancel'])
}
function feedback(){
 if(S.kind===0){
  bar('Symb','Func f1..f4 (0)','RAD');txt(128,46,'No functions',12,I,1);txt(128,65,'ENTER: edit f1',8,4,1);
  soft(['Edit','','','Win','','Calc'])
 }else if(S.kind===1){
  bar('Calc','RAD EXACT','USB 00:00','BUSY');txt(10,24,'> factor(x^28-1)',12);
  hint('ON: cancel');soft(['','','','','',''])
 }else if(S.kind===2){
  bar('Calc','RAD EXACT','USB 00:00');edge(4,76,248,19);caret(10,79,'sin(2+)',6);
  hint('Missing expression after +',true);soft(['CAS','Func','F<>D','Rad','Menu','Plot'])
 }else if(S.kind===3){bar('Files');confirmPage('File001.txt')}
}
function pythonPage(){
 if(S.scratch){
  bar('Python','RAM only','VIEWS: help');
  txt(8,19,'def square(x):',12);txt(8,33,'    return x*x',12);caret(8,48,S.buf,S.buf.length);soft(['Alpha','Space','Sym','Code','Run','Back'])
 }else{
  bar('MicroPython','','v1.28   /   2 files');
  ['Math demo  /  built in','average.py','series.py'].forEach((t,i)=>{let y=16+i*16;if(i===S.py)row(4,y,244,15);txt(10,y+1,t,12)});
  hint('SYMB: new     ENTER: preview     F5: run');soft(['View','Files','Reload','Help','Run','Back'])
 }
}
function unitsPage(){
 bar('Units','','USB 00:00');txt(8,17,'Length',12);txt(247,18,'01 / 16',8,4,2);box(8,31,240,1,C);box(8,30,15,2);
 for(let i=0;i<2;i++){
  let j=S.flip?1-i:i,y=35+32*i;
  if(i===S.units)row(5,y,246,28);
  txt(12,y+6,['1','3.2808398950131'][j],16,i?I:4);txt(208,y+8,['m','ft'][j],12)
 }
 hint('Up/Dn: row    L/R: unit    x^y: exponent');soft(['<Group','Group>','Swap','Chain','Insert','Back'])
}
function casPage(){
 bar('Calc','RAD EXACT','USB 00:00');sheet(10,17,236,92,'CAS Templates','1-0 / ENTER');
 box(128,34,1,70,C);
 templates.forEach((t,j)=>{
  let x=14+116*(j%2),y=34+Math.floor(j/2)*14;
  if(S.tpl===j)target(x,y,112,13,F,false);
  txt(x+5,y+3,(j+1)%10,8,5);txt(x+18,y+3,t)
 });soft(['CAS','Cat','rsolve','','Insert','Back'])
}
function routePage(){
 let n=S.route;
 if(n==='Keys'){bar('Key map','','USB 00:00');txt(8,19,'Study Lab',12);txt(8,36,'1 Units   2 Constants   3 Base-N');txt(8,53,'4 Matrix  5 Lists       6 Formulas');txt(8,70,'7 Solver  8 Probability 9 Complex');hint('1-9: direct access in Study Lab');soft(['Prev','Next','','','Open','Back']);return}
 const r={Term:20,Sys:21,Info:22,Constants:23,'Base-N':24,Matrices:25,Lists:26,Formulas:27,Solver:28,Chance:29,Complex:30,Menu:31,Window:32,Source:33}[n];
 buf.set(ref(r,0));labels=[];return
}
function render(st=s,d=st.d){
 S=st;mode=d;focus=null;labels=[];deckCells=[];buf=new Uint8Array(16256).fill(255);
 [desktop,labPage,symbols,setPage,calcPage,symPage,matrixPage,tablePage,plotPage,surfacePage,filesPage,feedback,pythonPage,unitsPage,casPage,routePage][S.sc]();
 return buf
}
