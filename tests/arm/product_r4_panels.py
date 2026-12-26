"""Side-by-side product changes. Unmodified 4bpp LCD captures, enlarged 2x with nearest-neighbor. Captions outside panels."""
import argparse,json,hashlib
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont
from studio_workflow_audit import hook_run,volume
from fatfs import PRIMARY,snapshot
def run(old,new,out,lang):
 target=out.with_name(out.name+'-'+str(lang));target.parent.mkdir(parents=True,exist_ok=True)
 data=b'L3\t[1,2,3]\n'; evidence={}
 rows=[('Home: priority order','首页：按任务价值排序','SH F5','SH F5'),('Engineering: model instead of template','工程：由模型和读数出发','SH F5 6','SH F5 6'),('One saved list: same F3, different result','已有一个列表：同按 F3，右侧直接得到统计','SH F5 F3 . .','SH F5 F3 . .'),('Former formula key: page removed','工程 F4：左侧打开范例；右侧不再有此功能','SH F5 6 F4','SH F5 6 F4')]
 image=Image.new('RGB',(1080,4*294+80),'#eaf0f3');d=ImageDraw.Draw(image)
 fontfile='/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc'
 font=ImageFont.truetype(fontfile,18,index=2)
 title=ImageFont.truetype(fontfile,24,index=2)
 d.text((25,10),('R3 · 上一版' if lang else 'R3 · previous'),font=title,fill='#31495c')
 d.text((553,10),('R4 · 精简重排' if lang else 'R4 · streamlined'),font=title,fill='#142e37')
 for i,(en,zh,r1,r2) in enumerate(rows):
  y=50+294*i; d.text((25,y),zh if lang else en,font=font,fill='#2c4853')
  for j,(elf,route) in enumerate(((old,r1),(new,r2))):
   disk=volume(lang,bool(lang)); disk.files[PRIMARY]=snapshot(45,data)
   frames=hook_run(elf,lang,False,route.split(),disk,False);f=frames[-1];raw=f['frame']
   assert len(raw)==128*127 and disk.files[PRIMARY]==snapshot(45,data) and disk.committed is None
   pix=bytes(v for b in raw for v in ((b>>4)*17,(b&15)*17))
   lcd=Image.frombytes('L',(256,127),pix).resize((512,254),Image.Resampling.NEAREST)
   x=26+j*528;d.rectangle((x-1,y+30,x+512,y+285),outline='#697e85');image.paste(lcd,(x,y+31))
   evidence[str((i,j))]={'keys':route,'frame_sha256':hashlib.sha256(raw).hexdigest(),'labels':f['text']}
 d.text((25,1232),'模拟器原始 LCD 帧；采样数据 L3 = [1, 2, 3]。' if lang else 'Original emulated LCD frames. Fixture: L3 = [1, 2, 3].',font=font,fill='#31495c')
 image.save(target.with_suffix('.png'));target.with_suffix('.json').write_text(json.dumps({'old':hashlib.sha256(old.read_bytes()).hexdigest(),'new':hashlib.sha256(new.read_bytes()).hexdigest(),'frames':evidence},ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('old',type=Path);p.add_argument('new',type=Path);p.add_argument('out',type=Path);p.add_argument('--lang',type=int,required=True)
 a=p.parse_args();run(a.old,a.new,a.out,a.lang)
