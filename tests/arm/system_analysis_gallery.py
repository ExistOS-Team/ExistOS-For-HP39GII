"""Linked 256x127 LCDs for H(s)=20/(1+s)^3, plus clearly separate editorial captions."""
from pathlib import Path
from system_analysis_flow import observe_run
from PIL import Image, ImageFont, ImageDraw
import argparse,hashlib,json
def gallery(elf,out):
 prefix='6 1 2 0 DOWN LEFT 3 LEFT 3 LEFT 1'
 cases=[('01  输入一个 H(s)','N=20，D 从左到右为 1、3、3、1。',''),('02  波特幅值','61 个对数频率点；横轴单位 rad/s。',' F5 1 '+'UP '*5),('03  奈奎斯特','正频与负频共轭镜像；十字标出 −1。',' F5 3 '+'UP '*5),('04  根轨迹','每个非负 K 对应一组三次根，深色标选中点。',' F5 4 UP UP'),('05  单位阶跃','开环输入输出响应，不是闭环稳定判定。',' F5 5 '+'UP '*5),('06  裕度候选','同一模型的 PM 与 GM 分行列出。',' F5 7 DOWN')]
 font='/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc'
 f=lambda q:ImageFont.truetype(font,q,index=2)
 sheet=Image.new('RGB',(1104,1086),'#f7f6f1');d=ImageDraw.Draw(sheet)
 d.text((24,14),'HP 39gII  /  系统分析',font=f(33),fill='#182425');d.text((25,65),'同一个三阶传递函数：20/(s+1)³    ·    实际 ARM 固件帧缓冲，非实机照片',font=f(20),fill='#455350')
 rec=[]
 for i,(title,desc,route) in enumerate(cases):
  _,frames=observe_run(elf,1,False,(prefix+route+' .').strip(),False);raw=frames[-2][1]
  pix=bytes(v for b in raw for v in ((b>>4)*17,(b&15)*17));lcd=Image.frombytes('L',(256,127),pix).resize((512,254),Image.Resampling.NEAREST)
  x=26+(i%2)*550;y=119+(i//2)*318
  d.text((x,y-9),title,font=f(20),fill='#153735');sheet.paste(lcd,(x,y+26))
  d.rectangle((x-1,y+25,x+512,y+280),outline='#9caaa5')
  d.text((x,y+282),desc,font=f(16),fill='#485450')
  rec.append([title,route.strip(),hashlib.sha256(raw).hexdigest()])
 sheet.save(out);out.with_suffix('.json').write_text(json.dumps({'elf':hashlib.sha256(elf.read_bytes()).hexdigest(),'lcd':rec},ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('elf',type=Path);a.add_argument('out',type=Path);t=a.parse_args();gallery(t.elf,t.out)
