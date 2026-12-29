#include "../sheet/SheetHost.h"
#include "CalcInternal.h"
#include "CalcLabSpectrum.h"
#include "CalcSpectrumApp.h"
#include "CalcLabBookPaint.h"
#include "VerifiedCsv.h"
namespace calc_internal {
using lab_spectrum::View;
static bool stopped(){return ll_vm_is_key_down(KEY_ON)!=0;}
static View *current(const lab_book::Book&b){
 View *v=b.columnState?b.columnState->spectrum:nullptr;
 return v&&!b.dirty&&v->revision==b.revision&&v->xc==b.xcol&&v->yc==b.ycol&&v->n==b.n?v:nullptr;
}
void openSpectrum(CalcState *st){
 auto &b=*st->book;
 if(b.loadBlocked||b.dirty||!b.ensureColumnState()){setToast(st,UI_TR("Cannot read table / RAM","无法读取表或内存不足"));return;}
 auto &state=*b.columnState;state.discardSpectrum();unsigned bad=0;
 using S=lab_spectrum::Status;auto r=lab_spectrum::analyze(b,state.spectrum,bad,stopped);
 if(r==S::OK){b.page=25;return;}
 const char *msg=r==S::Count?UI_TR("FFT needs 8,16,32,64,128,256 rows","FFT 行数：8,16,32,64,128,256"):
  r==S::Stopped?UI_TR("Cancelled; table kept","已取消，保留数据"):
  r==S::Memory?UI_TR("No RAM; table kept","内存不足，保留数据"):
  r==S::Range?UI_TR("FFT outside numeric range","FFT 数值超出范围"):nullptr;
 if(!msg){
  snprintf(st->scratch,sizeof(st->scratch),r==S::Spacing?UI_TR("Unequal/inverted time at row %u","第%u行：时间不等距或未递增"):UI_TR("Missing X/Y at row %u","第%u行：缺少 X/Y"),bad);msg=st->scratch;
 }
 setToast(st,msg);
}
static verified_csv::Result emitSpectrum(verified_csv::Sink&s,void*ctx){
 using R=verified_csv::Result;const auto&v=*static_cast<const View*>(ctx);
 if(!s.bytes("X,Y\r\n",5))return R::Io;
 for(unsigned k=0;k<v.bins();++k){
  if(stopped())return R::Stopped;
  char n[32];calc_decimal::format(n,v.freq(k),17);
  if(!s.bytes(n,strlen(n))||!s.bytes(",",1))return R::Io;
  calc_decimal::format(n,v.values()[k],17);if(!s.bytes(n,strlen(n))||!s.bytes("\r\n",2))return R::Io;
 }
 return R::OK;
}
static void exportSpectrum(CalcState*st,const View& v,unsigned slot){
 if(slot>=9)return;
 char dest[]="/DATA0.CSV",tmp[]="/DATA0.TMP";dest[5]=tmp[5]=char('1'+slot);
 using R=verified_csv::Result;const R r=verified_csv::publish(dest,tmp,emitSpectrum,const_cast<View*>(&v));
 const char *msg=r==R::Exists?UI_TR("CSV or TMP exists; pick another","CSV 或 TMP 已存在，请换槽"):
  r==R::Stopped?UI_TR("Cancelled; table kept","已取消，保留数据"):UI_TR("File I/O not confirmed","读写未确认");
 if(r==R::OK){st->book->page=25;snprintf(st->scratch,sizeof(st->scratch),UI_TR("f,amplitude: DATA%u.CSV","频率、幅值：DATA%u.CSV"),unsigned(slot+1));msg=st->scratch;}
 setToast(st,msg);
}
void spectrumKey(CalcState*st,uint32_t key){
 auto &b=*st->book;View*v=current(b);
 if(!v){if(b.columnState)b.columnState->discardSpectrum();b.page=13;b.menuSel=4;setToast(st,UI_TR("Data changed; open FFT again","数据已变，请重开 FFT"));return;}
 if(b.page==26){
  const auto s=lab_book::menuForPage(b);const auto r=datum::StandardMenu::handleKey(s,b.menuSel,key);
  if(key==KEY_ON||r.action==datum::MenuAction::Cancelled)b.page=25;
  else if(r.action==datum::MenuAction::Moved||r.action==datum::MenuAction::PageChanged)b.menuSel=uint8_t(r.index);
  else if(r.action==datum::MenuAction::Activated){b.menuSel=uint8_t(r.index);exportSpectrum(st,*v,r.index);}
  return;
 }
 if(key==KEY_ON||key==KEY_F6){b.columnState->discardSpectrum();b.page=13;b.menuSel=4;return;}
 if(key==KEY_F1){v->bin=v->peak;if(!v->peak)v->ac=false;return;}
 if(key==KEY_F2){v->ac=!v->ac;if(v->ac&&!v->bin)v->bin=v->peak?v->peak:1;return;}
 if(key==KEY_F4){b.menuSel=0;b.page=26;return;}
 if(key==KEY_PLOT||key==KEY_VIEWS){
  const uint8_t nextWin=uint8_t((v->win+1)%3);
  const bool prevAc=v->ac;const uint16_t prevBin=v->bin;
  b.columnState->discardSpectrum();unsigned bad=0;
  using S=lab_spectrum::Status;
  if(lab_spectrum::analyze(b,b.columnState->spectrum,bad,stopped,lab_spectrum::Window(nextWin))==S::OK){
   View*nv=current(b);
   if(nv){nv->ac=prevAc;nv->bin=prevBin<nv->bins()?prevBin:uint16_t(nv->bins()-1);if(nv->ac&&!nv->bin)nv->bin=nv->peak?nv->peak:1;}
  }else{b.page=13;b.menuSel=4;setToast(st,UI_TR("FFT window failed","窗函数计算失败"));}
  return;
 }
 if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN){
  int step=(key==KEY_UP||key==KEY_DOWN)?8:1;
  int k=int(v->bin)+(key==KEY_LEFT||key==KEY_DOWN?-step:step);
  if(k<int(v->ac))k=int(v->ac);if(k>=int(v->bins()))k=int(v->bins()-1);v->bin=uint16_t(k);return;
 }
 if(key==KEY_F3||key==KEY_F5){
  const double z=key==KEY_F3?v->freq(v->bin):v->values()[v->bin];char val[32];
  if(!transfer::literal(z,val)||insertStudyText(st,val,0)!=study::Error::None){setToast(st,UI_TR("Number outside Calc or draft full","数值超出范围或草稿已满"));return;}
  b.columnState->discardSpectrum();b.page=0;returnToCalc(st);
 }
}
void spectrumSoftkeys(const lab_book::Book&b,const char **labels){
 const View*v=current(b);if(!v)return;labels[0]=UI_TR("Peak","交流峰");labels[1]=v->ac?"+DC":"-DC";
 labels[2]=UI_TR("f>Calc","送频率");labels[3]="CSV";labels[4]=UI_TR("A>Calc","送幅值");
}
void drawSpectrum(UI_Display*d,const lab_book::Book&b){
 d->fillBand(0,14,256,98,UI_COL_WHITE);const auto*v=current(b);if(!v)return;
 constexpr int l=39,r=245,t=32,z=79;
 const double *amp=v->values();const unsigned n=v->bins(),k=v->bin;
 const double ymax=fmax(v->ac?0:amp[0],v->peak?amp[v->peak]:0);
 char num[32],value[48];calc_decimal::format(num,v->freq(k),7);
 snprintf(value,sizeof(value),"f=%s",num);d->draw_text_clipped(6,18,127,8,UI_COL_INK,-1,value);
 calc_decimal::format(num,amp[k],7);snprintf(value,sizeof(value),"A=%s",num);d->draw_text_clipped(135,18,117,8,UI_COL_INK,-1,value);
 d->draw_hline(l,r,z,UI_COL_RULE);d->draw_vline(l,t,z,UI_COL_RULE);
 for(unsigned j=0;j<3;++j){
  const int y=z-int(j)*(z-t)/2;
  lab_book::numberFit(d,num,ymax*(.5*j),3,34);
  d->draw_text_clipped(2,y-3,35,8,UI_COL_MUTED,-1,num);
  if(j&&ymax>0)for(int x=l+1;x<r;x+=5)d->draw_point(x,y,UI_COL_RULE);
 }
 for(unsigned i=v->ac?1:0;i<n;++i){
  const int x=l+int((r-l)*i/(n-1)),y=z-(ymax>0?int((amp[i]/ymax)*(z-t)+.5):0);
  if(y<z||i==k)d->draw_vline(x,y,z,i==k?UI_COL_INK:UI_COL_MUTED);
  if(i==k){d->draw_hline(x-2,x+2,y,UI_COL_INK);d->draw_point(x,y>t?y-1:y,UI_COL_INK);}
 }
 calc_decimal::format(num,v->df,6);snprintf(value,sizeof(value),"df=%s [1/X]",num);d->draw_text_clipped(6,84,135,8,UI_COL_MUTED,-1,value);
 snprintf(value,sizeof(value),"%s  k=%u/%u",v->ac?"AC":"DC+AC",k,n-1);d->draw_text_clipped(143,84,109,8,UI_COL_INK,-1,value);
 if(v->win==0){
  snprintf(value,sizeof(value),UI_TR("Time:%c  Signal:%c  N=%u","时间:%c  信号:%c  N=%u"),'A'+b.xcol,'A'+b.ycol,unsigned(v->n));
 }else{
  const char *wname=v->win==1?"Hann":UI_TR("Hamm","汉明窗");
  snprintf(value,sizeof(value),UI_TR("Time:%c Signal:%c N=%u [%s]","时间:%c 信号:%c N=%u %s"),'A'+b.xcol,'A'+b.ycol,unsigned(v->n),UIFontLabelStart(wname));
 }
 UI_Chrome::descriptionBand(d,value,nullptr,false);
}
}
__attribute__((noinline,section(".ui_cold_text")))
bool sheet::fftPeakBridge(unsigned n,const double (*rows)[4],const uint8_t *excluded,double &peakHz){
 double amp=NAN;
 return fftPeakBridgeEx(n,rows,0,1,excluded,0,peakHz,amp);
}
__attribute__((noinline,section(".ui_cold_text")))
bool sheet::fftPeakBridgeEx(unsigned n,const double (*rows)[4],unsigned xc,unsigned yc,
                            const uint8_t *excluded,uint8_t win,double &peakHz,double &peakAmp){
 peakHz=peakAmp=NAN;
 if(!n||n>256||!rows||!excluded||xc>=4||yc>=4||xc==yc)return false;
 unsigned m=0;
 double scale=0,prev=0,firstX=0,lastX=0;
 for(unsigned i=0;i<n;++i){
  if((excluded[i>>3]>>(i&7))&1)continue;
  const double x=rows[i][xc],y=rows[i][yc];
  if(!std::isfinite(x)||!std::isfinite(y))return false;
  if(fabs(x)>1e150||fabs(y)>1e150||(x&&fabs(x)<1e-150)||(y&&fabs(y)<1e-150))return false;
  if(!m)firstX=x;
  else if(!(x>prev))return false;
  prev=lastX=x;
  scale=fmax(scale,fabs(y));
  ++m;
 }
 if(m<8||m>256||(m&(m-1)))return false;
 const double dt=(lastX-firstX)/(m-1);
 if(!(dt>0))return false;
 unsigned k=0;
 for(unsigned i=0;i<n;++i){
  if((excluded[i>>3]>>(i&7))&1)continue;
  const double x=rows[i][xc];
  if(k&&fabs((x-prev)-dt)>dt*1e-6)return false;
  prev=x;++k;
 }
 const double df=(1./m)/dt;
 if(!std::isfinite(df)||df<=0||!std::isfinite(df*(m/2)))return false;
 double *a=static_cast<double*>(malloc(2*m*sizeof(double)));
 if(!a)return false;
 const auto w=lab_spectrum::Window(win<=2?win:0);
 const unsigned half=m/2;
 unsigned kept=0,j=0;
 double pair[2]={0,0};
 for(unsigned i=0;i<n;++i){
  if((excluded[i>>3]>>(i&7))&1)continue;
  const double wt=lab_spectrum::windowWeight(w,kept,m);
  pair[kept&1]=scale?(rows[i][yc]*wt)/scale:0.0;
  ++kept;
  if(!(kept&1)){
   a[2*j]=pair[0];a[2*j+1]=pair[1];
   unsigned h=half/2;while(h&&(j&h)){j^=h;h>>=1;}j^=h;
  }
 }
 unsigned peak=0;
 const auto st=lab_spectrum::computeRealFftInPlace(a,m,scale,nullptr,&peak);
 const bool ok=st==lab_spectrum::Status::OK&&peak&&a[peak]>0;
 if(ok){peakHz=df*peak;peakAmp=a[peak];}
 free(a);
 return ok;
}
