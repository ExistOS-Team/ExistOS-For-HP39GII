"""From repository root: python3 -B docs/ui/folio/studio.py. PIL + Playwright Chromium."""
import re,json,tarfile,base64,hashlib,os,sys
from pathlib import Path
from PIL import Image
from playwright.sync_api import sync_playwright
HERE=Path(__file__).resolve().parent
BASE=HERE.parents[2]
os.chdir(BASE)
def src(s):return (HERE/s).read_text(encoding='utf8')
def b64(b):return base64.b64encode(b).decode('ascii')
def sha(s):return hashlib.sha256(s).hexdigest()
def extract():
    f=Path('System/graphics/vgafont.c').read_text()
    with tarfile.open('build/ui-v36-polish/start.tgz') as z:
        v=z.extractfile('./docs/ui/preview.html').read().decode()
    glyph={}
    for h,n in zip([8,12,16],['VGA_Ascii_5x8','orp_Ascii_6x12','VGA_Ascii_8x16']):
        b=bytes(int(x,16) for x in re.findall('0x([0-9A-Fa-f]{2})',f.split(n)[1].split('};')[0]))[:95*h]
        assert len(b)==95*h and b64(b) in v
        glyph[h]=b64(b)
    print('Font ASCII exact; extracting grayscale frames',flush=True)
    # The test fixtures use the geometry of tests/arm/edition.py:png.
    # Compress each row-major native display by run length, not a webfont/screenshot.
    def unpack(p,col,row):
        x,y=8+528*col,8+270*row
        frame=p.crop((x,y,x+512,y+254)).resize((256,127),0)
        assert frame.resize((512,254),0).tobytes()==p.crop((x,y,x+512,y+254)).tobytes()
        pix=frame.tobytes()
        assert all(k%17==0 for k in pix)
        seq=bytearray(); i=0
        while i<len(pix):
            k=pix[i];j=i+1
            while j<min(len(pix),i+256) and pix[j]==k:j+=1
            seq.extend([k//17,j-i-1]);i=j
        return b64(seq)
    ref=[]
    for file in sorted(Path("build/ui-v36-polish/figures").glob('0[12345]-*.png')):
        assert sha(file.read_bytes()) in Path('build/ui-v36-polish/paper-only.sha256').read_text()
        p=Image.open(file)
        assert p.mode=='L' and p.size==(1584,1080)
        for row in range(4):
            ref.append([unpack(p,c,row) for c in range(3)])
    assert len(ref)==20
    extra=Path('build/ui-v36-polish/after10')
    for tag,idx in [('deck',6),('deck',7),('keys',0)]+[('lab',n) for n in range(2,10)]+[('calc',8),('pickers',6),('extras',9)]:
        ref.append([unpack(Image.open(extra/(tag+'.png')),idx%3,idx//3)])
    return json.dumps(glyph,separators=(',',':')),json.dumps(ref,separators=(',',':'))
def assemble():
    fonts,frames=extract()
    html=src("stage.html.in").replace('/*RASTER*/',src('raster.js')).replace('/*STUDIO*/',src('studio.js')).replace('__FONTS__',fonts).replace('__ARCHIVE__',frames)
    assert all(s not in html for s in ('http://','https://','fetch(','__ARCHIVE__','__FONTS__'))
    (HERE/'ExistOS-Datum.html').write_text(html,encoding='utf8')
def start(pw):
    browser=pw.chromium.launch(headless=True)
    page=browser.new_page(viewport={'width':1360,'height':980},offline=True)
    page.on('pageerror',lambda e:print('PAGE ERROR',str(e),flush=True))
    return browser,page
def loadpage(p):
    p.goto((HERE/'ExistOS-Datum.html').as_uri())
    p.wait_for_selector('#fkeys button',timeout=5000)
def trial(p):
    loadpage(p)
    print('Initial',p.evaluate('status()'))
    p.screenshot(path=str(HERE/'preview-desktop.png'))
    p.set_viewport_size({'width':390,'height':844})
    p.screenshot(path=str(HERE/'preview-phone.png'))
    p.set_viewport_size({'width':1360,'height':980})
    p.evaluate("""()=>{
      for(let i=0;i<16;i++)for(let d=0;d<4;d++)render(fresh(i,d));
      for(let i=0;i<20;i++)render(oldDesign(i));
    }""")
    print('Frame issues',p.evaluate('issues.slice(0,9)'))
if __name__=='__main__':
    assemble()
    with sync_playwright() as pw:
        b,p=start(pw)
        trial(p)
        b.close()
