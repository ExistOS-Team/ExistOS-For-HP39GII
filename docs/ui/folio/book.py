"""Make a PDF and an editable, repo-native companion from the review manuscript."""
from studio import *
from html import escape
from tempfile import TemporaryDirectory
import subprocess
md=src('UI_DESIGN_V3.md')
def makePlates(p):
 loadpage(p)
 (HERE/'plates').mkdir(exist_ok=True)
 r=p.evaluate("""()=>{
    const f=(sc,x={},d=3)=>render({...fresh(sc,d),...x}),out={};
    for(const [key,val] of Object.entries({
      'cover-apps':f(0),'cover-lab':f(1),en:ref(0,0),gray:ref(0,1),paper:ref(0,2),evolve:f(0),
      a:f(0,{},0),b:f(0,{},1),c:f(0,{},2),d:f(0),iteration2:f(1),'keys-A':f(2,{},0),'keys-D':f(2),
      levels:f(5),mono:f(5),'state-check':f(5),'state-edit':render(oldDesign(5)),
      card00:f(0),card04:f(0,{app:4}),filesfocus:f(0,{app:1}),shift:f(4,{sh:true,history:-1,draft:'sin(x)',caret:5}),
      list:f(3),locked:f(3,{set:5,scroll:1}),lab:f(1),code:f(2,{code:true,pad:4}),calc:f(4),cas:f(14),matrix:f(6),num:f(7),
      plot:f(8),plotmenu:render(oldDesign(19)),surface:f(9),trace:f(9,{trace:true}),empty:f(11),busy:f(11,{kind:1}),error:f(11,{kind:2}),
      confirm:f(10,{alert:true}),units:f(13),python:f(12)
    })){
     const c=document.createElement('canvas');c.width=256;c.height=127;paint(c,val,key==='mono'?1:0);out[key]=c.toDataURL().split(',')[1]
    }return out
 }""")
 for k,b in r.items():(HERE/'plates'/(k+'.png')).write_bytes(base64.b64decode(b))
 # Preserve the prototype's actual first pass (right, second row in the Lab pair).
 fonts,frames=extract()
 script=src("firstpass.js").replace("__FONTS__",fonts).replace("__ARCHIVE__",frames)
 p.goto('about:blank')
 p.set_content('<canvas id="first" width=256 height=127></canvas><script>'+script+'</script>')
 a=p.evaluate("""()=>{paint(document.getElementById('first'),render(fresh(1)));return first.toDataURL().split(',')[1]}""")
 (HERE/'plates/iteration1.png').write_bytes(base64.b64decode(a))
def inline(s):
 return re.sub(r'\*\*(.*?)\*\*',r'<strong>\1</strong>',escape(s))
def paragraphs(text):
 out='';lines=text.strip().splitlines()
 while lines:
  l=lines.pop(0)
  if not l:continue
  if l.startswith('!['):
   cap,srcfile=re.match(r'!\[(.*?)\]\((.*?)\)',l).groups()
   cap2,srcfile2=re.match(r'!\[(.*?)\]\((.*?)\)',lines.pop(0)).groups()
   out+='<div class="pair">'
   for c,f in [(cap,srcfile),(cap2,srcfile2)]:
    out+='<figure><img src="data:image/png;base64,'+b64((HERE/f).read_bytes())+'"><figcaption>'+inline(c)+'</figcaption></figure>'
   out+='</div>'
  elif l.startswith('### '):out+='<h3>'+inline(l[4:])+'</h3>'
  elif l.startswith('|'):
   out+='<table>'
   k=0
   while True:
    if k!=1:
     tag='th' if k==0 else 'td'
     out+='<tr>'+''.join('<'+tag+'>'+inline(c.strip())+'</'+tag+'>' for c in l.strip('|').split('|'))+'</tr>'
    k+=1
    if not lines or not lines[0].startswith('|'):break
    l=lines.pop(0)
   out+='</table>'
  elif l.startswith('- '):out+='<p class="bullet">'+inline(l[2:])+'</p>'
  else:out+='<p>'+inline(l)+'</p>'
 return out
style="""@page{size:880px 1244px;margin:0}
*{box-sizing:border-box}body{background:#dce2df;margin:0;color:#1c2a2b;font-family:"Noto Sans CJK SC",sans-serif;-webkit-print-color-adjust:exact;print-color-adjust:exact}
article{width:880px;height:1244px;margin:0 auto;position:relative;break-after:page;page-break-after:always;background:#fffefa;padding:45px 57px 57px}
article:last-child{break-after:auto;page-break-after:auto}
header,footer{display:flex;align-items:center;justify-content:space-between;font:600 14px/1.4 "Liberation Mono",monospace;color:#455456;letter-spacing:.025em}
header{border-bottom:1px solid #8a9b97;padding-bottom:16px}
footer{position:absolute;bottom:32px;border-top:1px solid #acb8b4;padding-top:12px;left:57px;right:57px;color:#516460;font-size:13px}
header b{font-size:20px;letter-spacing:-.04em;color:#075d58}
header b:before{content:"";display:inline-block;width:12px;height:14px;border:2px solid #075d58;border-left-width:6px;vertical-align:middle;margin-right:10px}
h1{margin:25px 0 21px;font-size:32px;line-height:1.4;font-weight:700;letter-spacing:.005em}
h1 span{display:inline-block;margin-right:14px;font:600 31px "Liberation Mono",monospace;color:#00645d}
h3{font-size:1.15em;margin:1em 0 .2em;color:#075a57}
section{line-height:1.73;font-size:17px;overflow-wrap:anywhere}
p{margin:.55em 0}strong{color:#034f49;font-weight:700}
.pair{display:grid;grid-template-columns:1fr 1fr;column-gap:22px;margin:1em 0}
figure{margin:0}img{width:100%;outline:1px solid #c1ccc8;image-rendering:pixelated;display:block}
figcaption{font-size:.82em;color:#586665;line-height:1.42;margin-top:.5em}
table{width:100%;border-collapse:collapse;font-size:.91em;line-height:1.5;margin:1em 0;border-top:1px solid #76938e}
th,td{text-align:left;padding:.5em .55em;vertical-align:top;border-bottom:1px solid #d6e0db}
th{background:#edf2ec;font-weight:650;color:#134640}
td:first-child{width:18%;color:#0c5751;font-weight:540}
article[data-i="14"] td:first-child{width:44%}
article[data-i="14"] td{width:18%}
article[data-i="03"] td:first-child{width:14%}
article[data-i="03"] td{width:21.5%}
p.bullet{padding-left:1.15em;position:relative}
p.bullet:before{position:absolute;left:0;top:.64em;content:"";width:.35em;height:.35em;background:#066860}
"""
def makeBook(p):
 pages=[]
 for part in md.split('\n## ')[1:]:
  name,body=part.split('\n',1)
  i,title=name.split('｜',1)
  pages.append('<article data-i="'+i+'"><header><b>ExistOS / Datum</b><div>HP 39gII　·　UI STUDY 03　/　256 × 127</div></header><h1><span>'+i+'</span>'+title+'</h1><section>'+paragraphs(body)+'</section><footer><div>EXISTOS　 /　 准线　 ·　 视觉规范与交互研究</div><div>'+i+' / 15</div></footer></article>')
 assert len(pages)==15
 html='<!doctype html><html lang="zh-CN"><meta charset=utf-8><title>ExistOS 准线 Datum 设计规范</title><style>'+style+'</style><body>'+''.join(pages)+'</body></html>'
 p.set_content(html)
 info=p.evaluate("""async()=>{
  await document.fonts.ready;let stat=[];
  for(let a of document.querySelectorAll('article')){
   const sec=a.querySelector('section'),limit=a.querySelector('footer').getBoundingClientRect().top-22;
   let f=19;
   while(f>12){
    sec.style.fontSize=f+'px';
    if(sec.getBoundingClientRect().bottom<=limit)break;
    f-=.25;
   }
   stat.push([a.dataset.i,f,Math.round(limit-sec.getBoundingClientRect().bottom),a.scrollWidth]);
  }return stat
 }""")
 print('book',info)
 assert all(i[1]>=13 and i[2]>=0 and i[3]<=880 for i in info)
 pdf=HERE/'ExistOS-Datum-Guide.pdf'
 p.pdf(path=str(pdf),prefer_css_page_size=True,print_background=True)
 raw=subprocess.check_output(['pdftotext',str(pdf),'-']).decode()
 assert raw.count('\f')==15 and '计算' in raw and '矩形' in raw
if __name__=='__main__':
 with sync_playwright() as pw:
    b,p=start(pw)
    makePlates(p); makeBook(p); b.close()
