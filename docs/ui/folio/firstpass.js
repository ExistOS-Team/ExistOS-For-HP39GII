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
 return {sc,d,app:0,lab:4,pad:1,code:false,set:4,ed:false,seg:0,hh:[6,59,55],val:[62,2,0,0],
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
 img.data.set([g,g,g,255],i*4)}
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
 else{edge(x,y,11,11,mode===0?B:A,F,1);txt(x+3,y+2,n,8,3)}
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
  let wave=[0,-3,-5,-4,-1,2,3,1,0];
  for(let i=0;i<5;i++)for(let k=0;k<9;k++){
    let u=x-16+3*k+2*i,v=y+5-2*i+wave[k];
    if(i)line(u-2,v+2,u,v,5);
    if(k)line(u-3,y+5-2*i+wave[k-1],u,v,i===0||i===4?1:4)
  }
 }else if(j===1){
  x-=9;y-=7;box(x,y,7,3);box(x+7,y+1,2,2);edge(x,y+2,19,12,I,F,1);box(x+1,y+4,17,1,6);box(x+1,y+5,17,1,C);
 }else if(j===2){
  edge(x-9,y-7,19,14,I,F,1);
  for(let k=0;k<2;k++){line(x-6+k,y-3,x-3+k,y);line(x-3+k,y,x-6+k,y+3)}
  box(x,y+2,6,2);
 }else if(j===4){
  const head=[0x07f0,0x1bf8,0x1ff8,0x00f8,0x3ff8,0x7ff8,0x7ff0,0x7000,0x7000,0x6000,0x2000];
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
 if(d===3){edge(130,17,122,67,B,F,1);box(190,20,1,61,C);box(133,50,116,1,C)}
 entries.forEach((t,j)=>{
  const large=j%3===0, col=j%3;
  let x=[4,130,193][col],y=17+(j>2?35:0),w=large?122:59,h=32;
  if(d===1){x=[5,128,191][col];w=[122,62,60][col];y=j>2?51:17;h=33}
  if(d===3&&!large){x=[0,132,192][col];w=58;h=30;y=j>2?52:19}
  if(d===0||(d===3&&large))edge(x,y,w,h,B,E,1);
  if(j===S.app)target(x,y,w,h);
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
 if(mode===3)for(let i=0;i<3;i++){let x=4+i*84;edge(x,16,80,80,B,F,1);for(let j=1;j<3;j++)box(x+4,15+27*j,72,1,C)}
 labs.forEach((name,i)=>{
  let x=4+i%3*84,y=16+Math.floor(i/3)*27;
  let h=mode===0?25:26;
  if(mode===0)edge(x,y,80,h,B,E,1);
  if(i===S.lab)target(x,y,80,h);
  keycap(x+5,y+2,i+1);txt(x+47,y+4,signs[i],8,5,1);txt(x+40,y+13,name,12,I,1);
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
   if(i===S.pad)target(x,y,w-2,15,F,false);
   let t=S.code?snippets[i]:chars[i]===' '?'space':chars[i];
   txt(x+(w>>1)-1,y+4,t,8,I,1)
  }
 }
 txt(6,101,S.code?values[S.pad]:'ENTER: insert symbol',8,4);
 soft(['','','Sym','Code','Insert','Back'],S.code?3:2)
}
function render(st=s,d=st.d){
 S=st;mode=d;focus=null;labels=[];deckCells=[];buf=new Uint8Array(16256).fill(255);
 [desktop,labPage,symbols][S.sc]();return buf
}
