"""Render the display model and measured historical frames on labelled review sheets."""
from studio import *
from io import BytesIO
from zipfile import ZipFile,ZIP_DEFLATED
import base64
def boards(p):
    loadpage(p)
    p.evaluate("""()=>{
    window.capture=(which)=>{
      let q,mat,cols,title,desc,lead,scale,tag,tail;let inkCount=Array.from(render(fresh())).reduce((n,v)=>n+Number((v>>4)<8)+Number((v&15)<8),0).toLocaleString('en-US');
      function qd(i,d=3,j={}){return render({...fresh(i,d),...j})}
      function item(label,data){return {label,data}}
      const alts=['A   单卡  /  每格独立','B   刻度盘  /  共用网格','C   留白  /  只标焦点','D   准线  /  依操作分组'];
      if(which===0){
        title='桌面 · 四种边界';desc='同一个 Calc 焦点，同一组入口。先看静止时的结构，再试连续移动。';cols=2;scale=3;
        mat=alts.map((label,d)=>item(label,qd(0,d)));tail='A、B、C 为独立概念。D 保留两块浅卡，让右侧四格共用一框。';
      }else if(which===1){
        title='从整格反色到分组边界';desc='同一张桌面，三代 ARM 仿真原屏与一张设计样机。';cols=2;scale=3;
        mat=['Ⅰ   英文终版  /  ARM','Ⅱ   灰阶初版  /  ARM','Ⅲ   白顶栏  /  ARM','Ⅳ   准线  /  提案'].map((label,d)=>item(label,d===3?qd(0):ref(0,d)));
        tail='深墨像素（0–7 阶）：8,914   /   5,516   /   2,468   /   '+inkCount+'。灰阶墨量不等于电量或实机对比度。'
      }else if(which===2){
        title='准线 · 六个落点';desc='文字、图标、数字不动。焦点只改变被离开与被进入的区域。';cols=2;scale=3;
        mat=[0,1,2,5,4,3].map((j,i)=>item(pad(i+1)+'    '+entries[j],qd(0,3,{app:j})));
        tail='按键路径：Calc → Files → Term ↓ Set ← Python ← 3D Plot ↑ Calc。'
      }else if(which===3){
        title='准线 · 场景图谱';desc='不同结构，使用不同的最小边界。';cols=3;scale=2;
        mat=[
         item('01   Apps  /  两张卡与一副框',qd(0)),item('02   Study Lab  /  九格',qd(1)),item('03   Python  /  符号键盘',qd(2)),
         item('04   Set  /  行焦点',qd(3)),item('05   Set  /  分段编辑',render(oldDesign(3))),item('06   Files  /  删除确认',qd(10,3,{alert:true})),
         item('07   Calc  /  活动记录',qd(4)),item('08   Symb  /  选中与聚焦',qd(5)),item('09   Matrix  /  单元格',qd(6)),
         item('10   Plot  /  第七项回拨',render(oldDesign(19))),item('11   NUM  /  数据经过首行',qd(7)),item('12   3D Plot  /  曲面读数',qd(9,3,{trace:true})),
         item('13   Units  /  数值与单位',qd(13)),item('14   CAS  /  十项模板',qd(14)),item('15   Calc  /  保留错误输入',qd(11,3,{kind:2}))
        ];tail='3D 工作区沿用 ARM 样本。其余为设计模型，不进行计算、不写入设备。';
      }else if(which===4){
        title='四种方向 · 同位置对照';desc='从上至下：Apps、Study Lab、符号、Set、矩阵。';cols=4;scale=2;
        mat=[];for(let scene of [0,1,2,3,6])for(let d=0;d<4;d++)mat.push(item(alts[d],qd(scene,d)));
        tail='前三个方向各有适用页面。准线把桌面、工具组与符号键盘的静态边界分开处理。'
      }else if(which===5){
        title='焦点 · 退化检查';desc='原灰、四档、黑白。移除浅灰后，仍需看得见下一步作用在哪里。';cols=3;scale=2;mat=[];
        for(let sc of [0,1,2,3,5,6])for(let j of [0,2,1])mat.push({...item(names[sc]+'  /  '+['16 级','2 级','4 级'][j],qd(sc,3,sc===0?{app:4}:{})),view:j});
        tail='数字阈值只检验形状。真实对比度、视角、残影、连按响应仍需在 LCD 上验收。'
      }
      const gap=34,P=52,W=scale*256,H=scale*127,R=Math.ceil(mat.length/cols),pitch=H+71;
      const b=document.createElement('canvas');b.width=P*2+W*cols+(cols-1)*gap;b.height=186+pitch*R+58;
      const ctx=b.getContext('2d'),ink='#172426',deep='#085b57',dim='#475c5d',rule='#c9d0cc';
      const write=(t,x,y,size=21,c=ink,bold=500,mono=false)=>{ctx.fillStyle=c;ctx.font=bold+' '+size+'px '+(mono?'"Liberation Mono",':'')+'"Noto Sans CJK SC",sans-serif';ctx.fillText(t,x,y)};
      ctx.fillStyle='#f5f5f0';ctx.fillRect(0,0,b.width,b.height);
      ctx.fillStyle=deep;ctx.fillRect(P,27,9,27);ctx.fillRect(P+14,27,16,5);ctx.fillRect(P+14,49,16,5);
      write('ExistOS   /   DATUM',P+45,49,24,deep,700,true);write('HP 39gII    /    256 × 127    /    4 bpp',b.width-P-490,49,20,dim,400,true);
      write(title,P,119,40,ink,700);write(desc,P,161,23,dim,400);
      ctx.fillStyle=rule;ctx.fillRect(P,184,b.width-2*P,2);
      const canvas=document.createElement('canvas');canvas.width=256;canvas.height=127;
      mat.forEach(({label,data,view},j)=>{
       let x=P+j%cols*(gap+W),y=237+Math.floor(j/cols)*pitch;
       write(label,x,y-16,21,(label.includes('准线')||label.startsWith('D '))?deep:ink,600);
       paint(canvas,data,view||0);
       ctx.fillStyle=rule;ctx.fillRect(x-2,y-2,W+4,H+4);ctx.imageSmoothingEnabled=false;ctx.drawImage(canvas,x,y,W,H)
      });
      write(tail,P,b.height-30,20,dim,400);
      return b.toDataURL().split(',')[1]
    }
    }""")
    for i,n in enumerate(['Desk-directions','Desk-evolution','Desk-motion','Atlas','Components','Contrast']):
        data=base64.b64decode(p.evaluate('i=>capture(i)',i))
        (HERE/('Datum-'+n+'.png')).write_bytes(data)
        print(n,len(data))
    frames=p.evaluate("""()=>{
      let a={},c=document.createElement('canvas');c.width=256;c.height=127;
      for(let d=0;d<4;d++)for(let i=0;i<15;i++){
       paint(c,render(fresh(i,d)));a[String.fromCharCode(65+d)+'-'+pad(i+1)+'-'+names[i]]=c.toDataURL().split(',')[1]
      }
      return a
    }""")
    with ZipFile(HERE/'native-frames.zip','w',ZIP_DEFLATED) as z:
        for label,token in frames.items():
            data=base64.b64decode(token)
            frame=Image.open(BytesIO(data))
            assert frame.size==(256,127)
            assert all(r==g==b and r%17==0 for _,(r,g,b) in frame.convert('RGB').getcolors())
            z.writestr(label+'.png',data)
    assert not p.evaluate('issues.length')
    print('Native frames:',len(frames),flush=True)
if __name__=='__main__':
 with sync_playwright() as pw:
    b,p=start(pw)
    boards(p)
    b.close()
