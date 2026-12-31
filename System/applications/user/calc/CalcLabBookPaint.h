#pragma once
#include "CalcLabBook.h"
#include "DatumMenu.h"
#include "DatumForm.h"
#include "DatumChrome.h"

namespace lab_book {
// The in-cell caret and real F5/F6 actions identify an ordinary edit.
// Spend a data row only on a genuine warning or a value too wide for its cell.
inline bool cellRibbon(const Book &b){return b.drop||b.repeating()||b.atEnd||strlen(b.raw)>8;}
inline unsigned visibleRows(const Book&b){return cellRibbon(b)?5:6;}

inline void numberFit(UI_Display *d,char (&out)[32],double v,int digits,int width){
 if(!std::isfinite(v)){strcpy(out,std::isinf(v)?"OVF":"·");return;}
 int excess;do{
  calc_decimal::format(out,v,digits);excess=int(strlen(out))-width/6;
  if(excess<=0||digits==1)break;
  digits=digits>excess?digits-excess:1;
 }while(true);
 (void)d;
}
inline void cell(UI_Display *d,const Book &b,unsigned i,unsigned c,int y){
 int x=24+c*58;bool current=i==b.row&&c==b.col&&!b.tabFocused;
 if(current){
  if(b.editingCell)UI_Chrome::inputField(d,x,y-1,57,13,b.fresh?2:1);
  else UI_Chrome::rowFocus(d,x,y-1,57,13,true);
 }
 char t[32],small[12];const char *s="";
 if(i==b.row&&c==b.col){
  s=b.raw;
  if(strlen(s)>8){memcpy(small,s,6);strcpy(small+6,"..");s=small;}
 }else{
  double v=b.repeating()&&i==b.n&&c==b.xcol?b.value(b.repeatRow,c):b.value(i,c);
  if(std::isfinite(v)){numberFit(d,t,v,8,51);s=t;}
 }
 d->draw_text_clipped(x+5,y+1,51,8,UI_COL_INK,-1,s);
 if(current&&b.editingCell){
  int cw=d->measure_text_px(s,8);
  if(cw<50)d->draw_vline(x+5+cw,y+1,y+9,UI_COL_INK);
 }
}
inline void activeCell(UI_Display *d,const Book &b){cell(d,b,b.row,b.col,28+14*(b.row<visibleRows(b)-1?b.row:visibleRows(b)-1));}
inline bool gridDelta(UI_Display *d,const Book &b,unsigned oldFocus,unsigned oldN){
 if(b.page||b.tabFocused||b.offerY||cellRibbon(b)||oldN>b.n||b.n-oldN>1)return false;
 constexpr unsigned count=6;
 const unsigned oldRow=oldFocus/cols,oldCol=oldFocus%cols,start=b.row>=count?b.row-count+1:0;
 const unsigned oldStart=oldRow>=count?oldRow-count+1:0;
 if(oldStart!=start||oldRow>oldN||oldRow>=rows||b.row>b.n)return false;
 d->setClip(0,14,255,111);
 const auto paint=[&](unsigned row,unsigned c){
  int y=28+14*int(row-start),x=24+58*c;
  d->fillBand(x,y-1,57,13,UI_COL_WHITE);
  if(row>start&&(row!=b.row||c!=b.col))d->draw_hline(x,x+56<251?x+56:251,y-1,UI_COL_RULE);
  cell(d,b,row,c,y);
 };
 if(b.n>oldN&&b.n<rows&&b.n>=start&&b.n-start<count){
  int y=28+14*int(b.n-start);char num[9];snprintf(num,sizeof(num),"%u",unsigned(b.n)+1);
  d->draw_text_raw(5,y+1,8,UI_COL_HELP,-1,num);
  for(unsigned c=0;c<cols;++c)cell(d,b,b.n,c,y);
 }
 // A caret-only edit affects one cell. Painting its old coordinates here
 // would paint the identical focus twice and broaden no damage.
 if(oldRow!=b.row||oldCol!=b.col)paint(oldRow,oldCol);
 paint(b.row,b.col);
 d->resetClip();return true;
}

inline int faceFor(const char* s){return UIFontIsLabel(s)?12:8;}
inline void number(char (&out)[32],double v,int digits){
 if(std::isfinite(v))calc_decimal::format(out,v,digits);
 else strcpy(out,std::isinf(v)?"OVF":"·");
}
inline void line(UI_Display *d,int y,const char *label,double v,unsigned h=15){
 char t[32];number(t,v,10);
 int face=faceFor(label);
 d->draw_text_clipped(8,UI_Chrome::baseline(y,h,face),106,face,UI_COL_INK,-1,label);
 d->draw_text_clipped(118,UI_Chrome::baseline(y,h,8),132,8,UI_COL_INK,-1,t);
}
struct Bilingual {const char *en,*zh;const char *get(bool chinese)const{return chinese?zh:en;}};
#define LAB_LABEL(en,zh) {en,UI_UTF8_MARK zh}
#define LAB_FIXED(s) {s,s}
inline const char* modelLabel(unsigned model){
 static constexpr Bilingual names[]={
  LAB_LABEL("Linear","线性"),LAB_LABEL("Quadratic","二次"),LAB_LABEL("Cubic","三次"),
  LAB_LABEL("Log","对数"),LAB_LABEL("Exponential","指数"),LAB_LABEL("Power","幂函数"),
  LAB_LABEL("Origin y=kx","过原点")};
 return names[model<lab_model::modelCount?model:unsigned(lab_model::Model::Power)].get(ui_language_zh);
}
inline const char* modelDesc(unsigned model){
 static constexpr Bilingual descs[]={
  LAB_LABEL("y=a*x+b linear trend","线性 y=a*x+b，通用趋势拟合"),
  LAB_LABEL("y=a*x^2+b*x+c quadratic","二次 y=a*x^2+b*x+c"),
  LAB_LABEL("y=a*x^3+b*x^2+c*x+d cubic","三次 y=a*x^3+b*x^2+c*x+d"),
  LAB_LABEL("y=a*ln(x)+b (req X>0)","对数 y=a*ln(x)+b，要求 X>0"),
  LAB_LABEL("y=A*exp(k*x) (req Y>0)","指数 y=A*exp(k*x)，要求 Y>0"),
  LAB_LABEL("y=A*x^k (req X>0, Y>0)","幂函数 y=A*x^k，要求 X>0 且 Y>0"),
  LAB_LABEL("y=k*x no intercept","过原点 y=k*x，无截距")};
 return descs[model<lab_model::modelCount?model:0].get(ui_language_zh);
}

// Declarative DatumMenu builders (shared between paint and key handlers!).
inline const char *colMenuLabel(void*,unsigned i,char*,size_t){
 static constexpr Bilingual items[]={
  LAB_LABEL("Set X","设为X"),LAB_LABEL("Set Y","设为Y"),LAB_LABEL("Formula","列公式"),
  LAB_LABEL("Repeat","重复测量"),LAB_LABEL("Import L","导入列表"),LAB_LABEL("Export L","导出列表"),
  LAB_LABEL("Sort","排序"),LAB_LABEL("Clear col","清空列"),LAB_LABEL("Transform","列变换")};
 return items[i<9?i:0].get(ui_language_zh);
}
inline const char *colMenuDesc(void*,unsigned i,char*,size_t){
 static constexpr Bilingual notes[]={
  LAB_LABEL("Set current column as independent X","将当前列设为自变量X"),
  LAB_LABEL("Set current column as dependent Y","将当前列设为因变量Y"),
  LAB_LABEL("Compute column from formula","按公式计算整列"),
  LAB_LABEL("Repeat Y at the current X","当前X的重复测量"),
  LAB_LABEL("Copy from a CAS list L1-L9","从CAS列表导入空列"),
  LAB_LABEL("Copy to an empty CAS list","导出当前列到空列表"),
  LAB_LABEL("Sort all rows by this column","按当前列排序，整行联动"),
  LAB_LABEL("Clear values and uB; keep others","仅清除本列数值及uB"),
  LAB_LABEL("Derivative or cumulative trapz","数值微分或累积梯形积分")};
 return notes[i<9?i:0].get(ui_language_zh);
}
inline const char *rowMenuLabel(void*,unsigned i,char*,size_t){
 static constexpr Bilingual items[]={
  LAB_LABEL("Insert row","插入行"),LAB_LABEL("Delete row","删本行"),LAB_LABEL("Repeat Y","重复测"),
  LAB_LABEL("Top row","跳首行"),LAB_LABEL("Last row","跳末行")};
 return items[i<5?i:0].get(ui_language_zh);
}
inline const char *rowMenuDesc(void*,unsigned i,char*,size_t){
 static constexpr Bilingual notes[]={
  LAB_LABEL("Insert blank row above cursor","在当前行插入空行"),
  LAB_LABEL("Delete all 4 values in this row","删除当前行四列数值"),
  LAB_LABEL("Repeat Y at current X","当前X连续录重复Y"),
  LAB_LABEL("Jump to row 1","跳至第1行"),
  LAB_LABEL("Jump to last entry row","跳至末行")};
 return notes[i<5?i:0].get(ui_language_zh);
}
inline const char *fileMenuLabel(void*,unsigned i,char*,size_t){
 static constexpr Bilingual items[]={
  LAB_LABEL("Save data","保存数据"),LAB_LABEL("Import L","导入列表"),LAB_LABEL("Export L","导出列表"),
  LAB_LABEL("Copy col","复制本列"),LAB_LABEL("Restore pts","恢复排除"),
  LAB_LABEL("Import CSV","导入 CSV"),LAB_LABEL("Export CSV","导出 CSV")};
 return items[i<7?i:0].get(ui_language_zh);
}
inline const char *fileMenuDesc(void*,unsigned i,char*,size_t){
 static constexpr Bilingual notes[]={
  LAB_LABEL("Save data, model and selection","保存数据、模型和排除点"),
  LAB_LABEL("Import from CAS list L1-L9","从CAS列表导入空列"),
  LAB_LABEL("Export column to empty L1-L9","导出当前列到空列表"),
  LAB_LABEL("Copy column to clipboard","复制本列数值"),
  LAB_LABEL("Restore all excluded fit points","恢复全部排除点"),
  LAB_LABEL("CSV numbers into an empty table","CSV 数值导入空表"),LAB_LABEL("Write A-D to a new CSV file","导出 A-D 到新 CSV 文件")};
 return notes[i<7?i:0].get(ui_language_zh);
}
inline const char *csvSlotLabel(void*,unsigned i,char *out,size_t cap){snprintf(out,cap,"DATA%u.CSV",(i+1)%10);return out;}
inline const char *csvSlotDesc(void *ctx,unsigned,char*,size_t){
 return static_cast<const Book*>(ctx)->page==23?UI_TR("Read from disk root; numbers only","从根目录读取数值"):
        UI_TR("New file at disk root; never replace","新建根目录文件，不覆盖");
}
inline const char *plotMenuLabel(void*,unsigned i,char*,size_t){
 static constexpr Bilingual items[]={
  LAB_LABEL("Scatter+fit","散点与拟合"),LAB_LABEL("Histogram","直方图"),
  LAB_LABEL("Box plot","箱线图"),LAB_LABEL("Residual","残差图"),LAB_LABEL("FFT spectrum","FFT 频谱")};
 return items[i<5?i:0].get(ui_language_zh);
}
inline const char *plotMenuDesc(void*,unsigned i,char*,size_t){
 static constexpr Bilingual notes[]={
  LAB_LABEL("Plot X-Y scatter and active fit","绘制X-Y散点与拟合曲线"),
  LAB_LABEL("Plot frequency histogram of column","绘制当前列直方图"),
  LAB_LABEL("Plot 5-number box plot of column","绘制当前列箱线图"),
  LAB_LABEL("Plot residuals and exclude outliers","绘制残差与异常点"),LAB_LABEL("Evenly spaced X,Y: amplitude vs freq","等距 X 与信号 Y：单边幅度谱")};
 return notes[i<5?i:0].get(ui_language_zh);
}
inline const char *sortMenuLabel(void*,unsigned i,char*,size_t){
 return i?UI_TR("Descending","降序"):UI_TR("Ascending","升序");
}
inline const char *sortMenuDesc(void*,unsigned i,char*,size_t){
 return i?UI_TR("Largest first; missing last","按数值从大到小排序"):UI_TR("Smallest first; missing last","按数值从小到大排序");
}
inline const char *transformMenuLabel(void*,unsigned i,char*,size_t){
 return i?UI_TR("Integral trapz","积分 trapz"):UI_TR("Deriv dY/dX","微分 dY/dX");
}
inline const char *transformMenuDesc(void*,unsigned i,char*,size_t){
 return i?UI_TR("Cumulative trapezoid integral","累积梯形积分"):UI_TR("Numerical derivative dY/dX","数值导数");
}
inline const char *modelMenuLabel(void*,unsigned i,char*,size_t){
 return modelLabel(i);
}
inline const char *modelMenuDesc(void*,unsigned i,char*,size_t){
 return modelDesc(i);
}
inline const char *compareMenuLabel(void*,unsigned i,char*,size_t){
 return i==6?UI_TR("Origin","过原点"):i==4?UI_TR("Exp","指数"):modelLabel(i);
}
inline const char *compareMenuRight(void *ctx,unsigned i,char *buf,size_t cap){
 const auto *b=static_cast<const Book*>(ctx);
 if(!b||!b->studyState||!b->studyState->compareReady||i>=lab_model::modelCount){buf[0]=0;return buf;}
 const auto &f=b->studyState->fits[i];
 if(!f.valid){snprintf(buf,cap,"--");return buf;}
 char r2[32],rm[32];
 numberFit(nullptr,r2,f.r2,4,36);
 numberFit(nullptr,rm,f.rmse,3,30);
 snprintf(buf,cap,"R2=%s E=%s",r2,rm);
 return buf;
}
inline const char *compareMenuDesc(void *ctx,unsigned i,char *buf,size_t cap){
 const auto *b=static_cast<const Book*>(ctx);
 if(!b||!b->studyState||!b->studyState->compareReady||i>=lab_model::modelCount)return modelDesc(i);
 const auto &f=b->studyState->fits[i];
 if(!f.valid)return UI_TR("Invalid domain or fit","数据范围或拟合条件不符");
 char r2[32],rm[32];
 numberFit(nullptr,r2,f.r2,6,48);
 numberFit(nullptr,rm,f.rmse,5,42);
 snprintf(buf,cap,ui_language_zh?UI_UTF8_MARK "1-5选用 R2=%s RMSE=%s":"1-5 adopt R2=%s RMSE=%s",r2,rm);
 return buf;
}
inline datum::MenuSource menuForPage(const Book &b){
 datum::MenuSource s{};
 s.ctx=const_cast<Book*>(&b);
 s.layout=datum::MenuLayout::TwoCol;
 switch(b.page){
  case 3:  s.count=9; s.labelFn=colMenuLabel; s.descFn=colMenuDesc; break;
  case 10: s.count=lab_model::modelCount; s.labelFn=modelMenuLabel; s.descFn=modelMenuDesc; break;
  case 13: s.count=5; s.labelFn=plotMenuLabel; s.descFn=plotMenuDesc; break;
  case 16: s.count=2; s.labelFn=sortMenuLabel; s.descFn=sortMenuDesc; break;
  case 18:
   s.layout=datum::MenuLayout::OneCol;
   s.count=lab_model::modelCount;
   s.labelFn=compareMenuLabel; s.rightFn=compareMenuRight; s.descFn=compareMenuDesc;
   break;
  case 20: s.count=5; s.labelFn=rowMenuLabel; s.descFn=rowMenuDesc; break;
  case 23: case 24: case 26: s.count=10; s.labelFn=csvSlotLabel; s.descFn=csvSlotDesc; break;
  case 21: s.count=7; s.labelFn=fileMenuLabel; s.descFn=fileMenuDesc; break;
  case 22: s.count=2; s.labelFn=transformMenuLabel; s.descFn=transformMenuDesc; break;
  default: s.count=0; break;
 }
 return s;
}
inline bool isDatumMenuPage(unsigned page){
 return page==3||page==10||page==13||page==16||page==18||page==20||page==21||page==22||page==23||page==24||page==26;
}
inline bool isTopTabPage(const Book &b){
 return b.page==0||b.page==12||b.page==1;
}

__attribute__((noinline)) inline void rightNumber(UI_Display *d,int right,int y,int width,double value,unsigned digits){
 char v[32];numberFit(d,v,value,digits,width);d->draw_text_clipped(right-d->measure_text_px(v,8),y,width,8,UI_COL_INK,-1,v);
}
inline void summaryCell(UI_Display *d,int col,int row,const char* name,double value,bool selected){
 const int x=128*col,y=UI_Chrome::FullRows::at(row),h=16;
 const int face=faceFor(name);UI_Chrome::rowFocus(d,x+3,y,122,h,selected);
 d->draw_text_clipped(x+10,UI_Chrome::baseline(y,h,face),38,face,UI_COL_MUTED,-1,name);
 rightNumber(d,x+122,UI_Chrome::baseline(y,h,8),72,value,8);
}
inline const char *title(const Book &b){
 static constexpr Bilingual titles[]={
  LAB_LABEL("Data","数据"),LAB_LABEL("Fit","拟合"),LAB_LABEL("Measurement","不确定度"),LAB_LABEL("Columns","列操作"),
  LAB_LABEL("Type B uncertainty","B类不确定度"),LAB_LABEL("Residual row","逐行残差"),LAB_LABEL("Data","数据"),LAB_LABEL("Data","数据"),
  LAB_LABEL("Column formula","列公式"),LAB_LABEL("Confirm formula","确认列公式"),LAB_LABEL("Choose model","选择模型"),LAB_LABEL("Data","数据"),
  LAB_LABEL("Column stats","列统计"),LAB_LABEL("Data plots","数据图"),LAB_LABEL("Resid plot","残差图"),LAB_LABEL("Clear column","清空列"),
  LAB_LABEL("Sort rows","排序"),LAB_LABEL("Transform","列变换"),LAB_LABEL("Compare fits","拟合横评"),LAB_LABEL("Parameters & SE","参数与标准误"),
  LAB_LABEL("Row actions","行操作"),LAB_LABEL("File","文件"),LAB_LABEL("Transform","列变换"),
  LAB_LABEL("Import CSV","导入 CSV"),LAB_LABEL("Export CSV","导出 CSV"),LAB_LABEL("FFT spectrum","FFT 频谱"),LAB_LABEL("FFT to CSV","频谱到 CSV")};
 if(b.page==9&&b.columnState&&b.columnState->method)return UI_TR("Confirm transform","确认列变换");
 return titles[b.page<sizeof(titles)/sizeof(*titles)?b.page:0].get(ui_language_zh);
}
inline void status(const Book &b,char (&out)[48]){
 out[0]=0;
 switch(b.page){
 case 0:snprintf(out,sizeof(out),"%s%u/256",b.loadBlocked?UI_TR("Locked ","锁定 "):b.changed||b.dirty?UI_TR("Unsaved ","未保存 "):"",unsigned(b.n));break;
 case 1:{
  const char *m=b.model==unsigned(lab_model::Model::Origin)?"y=kx":modelLabel(b.model);
  if(b.analysis.valid)snprintf(out,sizeof(out),"%s %u/%u",m[0]==0x1f?m+1:m,unsigned(b.analysis.used),unsigned(b.n));
  else snprintf(out,sizeof(out),"%s",m);break;}
 case 2:snprintf(out,sizeof(out),UI_TR("n=%u miss=%u","n=%u 缺失%u"),unsigned(b.measures.used),unsigned(b.measures.missing));break;
 case 3:case 12:{unsigned valid=0;for(unsigned i=0;i<b.n;++i)valid+=std::isfinite(b.value(i,b.col));
  if(b.page==3)snprintf(out,sizeof(out),UI_TR("%c n=%u miss=%u","%c n=%u 缺失%u"),'A'+b.col,valid,unsigned(b.n)-valid);
  else snprintf(out,sizeof(out),UI_TR("%c miss=%u","%c 缺失%u"),'A'+b.col,unsigned(b.n)-valid);break;}
 case 15:case 16:case 22:snprintf(out,sizeof(out),UI_TR("Column %c","%c 列"),'A'+b.col);break;
 case 4:strcpy(out,"uB");break;
 case 5:case 14:{
  const char *ex=(b.paired(b.row)&&b.isExcluded(b.row))?(ui_language_zh?" [排除]":" [ex]"):"";
  snprintf(out,sizeof(out),b.analysis.valid&&b.row==b.analysis.worstRow?UI_TR("Max |e| %u/%u%s","最大|e| %u/%u%s"):UI_TR("Row %u/%u%s","行 %u/%u%s"),unsigned(b.row+1),unsigned(b.n),ex);break;}
 case 8:case 9:if(b.columnState)snprintf(out,sizeof(out),"%c =",'A'+b.columnState->target);break;
 case 10:case 13:snprintf(out,sizeof(out),"X:%c Y:%c",'A'+b.xcol,'A'+b.ycol);break;
 case 18:case 19:snprintf(out,sizeof(out),"%c:%c n=%u",'A'+b.xcol,'A'+b.ycol,unsigned(b.analysis.valid?b.analysis.used:b.n));break;
 case 20:snprintf(out,sizeof(out),UI_TR("Row %u/%u","行 %u/%u"),unsigned(b.row+1),unsigned(b.n));break;
 case 21:{const unsigned ex=b.excludedCount();if(ex)snprintf(out,sizeof(out),UI_TR("Ex %u","排除 %u"),ex);else snprintf(out,sizeof(out),"%u/256",unsigned(b.n));break;}
 }
}
// Light non-inverted wrapper around DatumMenu::draw (慎用整体反色设计).
inline void drawLightMenu(UI_Display *d,const datum::MenuSource &src,unsigned sel){
 const bool twoCol=src.layout==datum::MenuLayout::TwoCol;
 const unsigned per=datum::MenuMetrics::perPage(src.layout);
 const unsigned page=src.count?(sel<src.count?sel:0)/per:0;
 const unsigned first=page*per;
 const int rowH=datum::MenuMetrics::rowH;
 const int colW=twoCol?datum::MenuMetrics::col2W:datum::MenuMetrics::col1W;
 if(twoCol){
  unsigned vis=src.count>first?src.count-first:0;if(vis>per)vis=per;
  const unsigned usedRows=vis?(vis+1U)/2U:0U;
  if(usedRows){
   const int y1=datum::MenuMetrics::rowAt(int(usedRows))-3;
   d->draw_vline(datum::MenuMetrics::col2DivX,16,y1>16?y1:16,UI_COL_GROUP);
  }
 }
 char lbuf[48],rbuf[48],dbuf[64];
 for(unsigned slot=0;slot<per;++slot){
  const unsigned idx=first+slot;
  if(idx>=src.count)break;
  const int row=twoCol?int(slot/2U):int(slot);
  const int x=twoCol?((slot&1U)?datum::MenuMetrics::col2RightX:datum::MenuMetrics::col2LeftX):datum::MenuMetrics::marginX;
  const int y=datum::MenuMetrics::rowAt(row);
  const bool active=(idx==sel);
  const char digit=datum::MenuMetrics::digitFor(slot);
  const char *label=src.labelFn(src.ctx,idx,lbuf,sizeof(lbuf));
  const char *right=src.rightFn?src.rightFn(src.ctx,idx,rbuf,sizeof(rbuf)):nullptr;
  if(active){
   d->draw_round_rect(x,y+1,colW,rowH-1,-1,UI_COL_FOCUS_BG);
   d->draw_rect(x+1,y+3,2,rowH-5,-1,UI_COL_INK);
  }else if(!twoCol&&(row&1)){
   d->draw_rect(x,y+1,colW,rowH-1,-1,UI_COL_ALT_ROW);
  }
  int tx=x+5;
  if(digit){
   const int by=y+(rowH-11)/2;
   if(active){
    d->draw_round_rect(tx,by,11,11,UI_COL_INK,UI_COL_WHITE);
    d->draw_char_ascii(tx+3,by+2,digit,8,UI_COL_INK,-1);
   }else{
    d->draw_round_rect(tx,by,11,11,-1,UI_COL_INDEX);
    d->draw_char_ascii(tx+3,by+2,digit,8,UI_COL_INK,-1);
   }
   tx+=15;
  }
  const int face=faceFor(label);
  int rw=0;
  if(right&&*right){
   const int rf=faceFor(right);
   rw=d->measure_text_px(right,rf);
   const int maxR=twoCol?colW/2-6:colW-64;
   if(rw>maxR)rw=maxR;
   d->draw_text_clipped(x+colW-4-rw,UI_Chrome::baseline(y+1,rowH-1,rf),rw,rf,active?UI_COL_INK:UI_COL_MUTED,-1,right);
   rw+=6;
  }
  d->draw_text_clipped(tx,UI_Chrome::baseline(y+1,rowH-1,face),x+colW-tx-3-rw,face,UI_COL_INK,-1,label);
 }
 if(datum::MenuMetrics::hasDesc(src.layout)&&src.descFn){
  const char *desc=src.descFn(src.ctx,sel<src.count?sel:0,dbuf,sizeof(dbuf));
  UI_Chrome::descriptionBand(d,desc?desc:"",nullptr,false);
 }
}
inline void residualGraph(UI_Display *d,const Book &b){
 const auto &f=b.analysis;
 if(!f.valid){d->draw_text_raw(8,48,12,UI_COL_INK,-1,UI_TR("Invalid domain or fit","数据范围或拟合条件不符"));return;}
 double lo=INFINITY,hi=-INFINITY,emax=0;
 for(unsigned i=0;i<b.n;++i)if(b.paired(i)){
  const double x=b.value(i,b.xcol),e=b.value(i,b.ycol)-f.predict(x);
  if(std::isfinite(e)){lo=fmin(lo,x);hi=fmax(hi,x);emax=fmax(emax,fabs(e));}
 }
 if(!std::isfinite(lo))return;
 constexpr int l=64,r=247,t=16,z=78,mid=(t+z)/2;
 const double span=hi-lo,scale=emax?emax:1.;
 auto px=[&](double x){return lo==hi?(l+r)/2:l+int((x-lo)/span*(r-l)+.5);};
 auto py=[&](double e){return mid-int(e/scale*(mid-t)+(e>=0?.5:-.5));};
 char v[32];if(emax){numberFit(d,v,emax,6,56);d->draw_text_clipped(5,t-1,56,8,UI_COL_MUTED,-1,v);}
 d->draw_text_raw(5,mid-3,8,UI_COL_MUTED,-1,"0");
 if(emax){numberFit(d,v,-emax,6,56);d->draw_text_clipped(5,z-7,56,8,UI_COL_MUTED,-1,v);}
 d->draw_vline(l,t,z,UI_COL_RULE);
 d->draw_hline(l,r,mid,UI_COL_MUTED);
 d->draw_hline(l,r,z,UI_COL_RULE);
 for(unsigned i=0;i<b.n;++i)if(b.paired(i)){
  const double x=b.value(i,b.xcol),e=b.value(i,b.ycol)-f.predict(x);
  if(!std::isfinite(e))continue;
  const int a=px(x),yy=py(e);
  if(b.isExcluded(i)){
   // Hollow marker: measured point not included in the fit.
   d->draw_rect(a>l+1?a-2:l,yy>t+1?yy-2:t,5,5,UI_COL_INK,UI_COL_WHITE);
  }else{
   d->draw_rect(a>l?a-1:l,yy>t?yy-1:t,3,3,-1,UI_COL_INK);
  }
 }
 if(b.paired(b.row)){
  const double x=b.value(b.row,b.xcol),e=b.value(b.row,b.ycol)-f.predict(x);
  if(std::isfinite(e)){
   const int a=px(x),yy=py(e),x0=a>l+3?a-3:l,x1=a<r-3?a+3:r,
     y0=yy>t+3?yy-3:t,y1=yy<z-3?yy+3:z;
   d->draw_rect(x0,y0,x1-x0+1,y1-y0+1,UI_COL_INK,-1);
   char lineL[48],lineR[48],t1[32],t2[32];
   numberFit(d,t1,x,6,56);numberFit(d,t2,e,6,56);
   snprintf(lineL,sizeof(lineL),"#%u x=%s%s",unsigned(b.row+1),t1,b.isExcluded(b.row)?(ui_language_zh?"*":"[ex]"):"");
   snprintf(lineR,sizeof(lineR),"e=%s",t2);
   UI_Chrome::descriptionBand(d,lineL,lineR,false);
  }
 }else{
  UI_Chrome::descriptionBand(d,UI_TR("UP max |e| | F3 exclude/restore","上键最大|e| F3排除/恢复"),nullptr,false);
 }
 numberFit(d,v,lo,8,88);
 if(lo==hi)d->draw_text_centered(l,82,r-l+1,8,UI_COL_MUTED,-1,v);
 else{
  d->draw_text_clipped(l,82,88,8,UI_COL_MUTED,-1,v);
  numberFit(d,v,hi,8,88);int w=d->measure_text_px(v,8);
  d->draw_text_clipped(r-w+1,82,w,8,UI_COL_MUTED,-1,v);
 }
}
inline void drawFitDashboard(UI_Display *d,const Book &b){
 if(b.selection==Selection::Unavailable){
  d->draw_text_centered(8,36,240,12,UI_COL_INK,-1,UI_TR("Fit selection unreadable","排除记录读取失败"));
  UI_Chrome::descriptionBand(d,UI_TR("Table > File > Restore all","数据表 > 文件 > 恢复全部"),nullptr,true);
  return;
 }
 const auto &f=b.analysis;
 using lab_model::Model;
 if(!f.valid){
  d->draw_text_centered(8,36,240,12,UI_COL_INK,-1,UI_TR("Invalid domain or fit","数据范围或拟合条件不符"));
  UI_Chrome::descriptionBand(d,modelDesc(b.model),nullptr,true);
  return;
 }
 // Row 0 (y=14..29): Model pill + (X->Y, n=used, excluded count)
 const unsigned ex=b.excludedCount();
 char badge[24],meta[48];
 snprintf(badge,sizeof(badge),"%s",modelLabel(b.model));
 if(ex)snprintf(meta,sizeof(meta),UI_TR("%c->%c n=%u ex=%u","%c->%c n=%u 排除%u"),'A'+b.xcol,'A'+b.ycol,unsigned(f.used),ex);
 else snprintf(meta,sizeof(meta),"%c->%c  n=%u",'A'+b.xcol,'A'+b.ycol,unsigned(f.used));
 const int bf=faceFor(badge),bw=d->measure_text_px(badge,bf)+10;
 d->draw_round_rect(4,16,bw,13,UI_COL_INK,UI_COL_PILL_BG);
 d->draw_text_centered(4,16,bw,bf,UI_COL_INK,-1,badge);
 const int mf=faceFor(meta);
 d->draw_text_clipped(bw+10,UI_Chrome::baseline(15,15,mf),250-bw-10,mf,UI_COL_MUTED,-1,meta);

 // Row 1 (y=31..46): Prominent original-coordinate equation box (light paper, crisp border)
 d->draw_round_rect(4,31,248,17,UI_COL_BORDER,UI_COL_ALT_ROW);
 char eq[128];
 if(f.originalValid&&b.shortEquation(eq,sizeof(eq)))
  d->draw_text_clipped(8,36,240,8,UI_COL_INK,-1,eq);
 else
  d->draw_text_clipped(8,33,240,12,UI_COL_MUTED,-1,UI_TR("Original expansion unstable","原坐标展开不稳定"));

 // Row 2 (y=51..71): R^2 and RMSE side-by-side metric cards (+ live ΔR^2 if points excluded)
 d->draw_round_rect(4,51,122,22,UI_COL_BORDER,UI_COL_WHITE);
 d->draw_round_rect(130,51,122,22,UI_COL_BORDER,UI_COL_WHITE);
 d->draw_text_raw(9,54,8,UI_COL_MUTED,-1,lab_model::throughOrigin(f.model)?"R^2(0)":"R^2");
 char num[32];numberFit(d,num,f.r2,6,78);
 d->draw_text_clipped(9,63,112,8,UI_COL_INK,-1,num);
 if(ex){
  const double baseR2=b.unmaskedR2();
  if(std::isfinite(f.r2)&&std::isfinite(baseR2)){
   char dr[40],dt[32];numberFit(d,dt,f.r2-baseR2,3,42);
   snprintf(dr,sizeof(dr),"d=%s%s",f.r2>=baseR2?"+":"",dt);
   d->draw_text_clipped(122-d->measure_text_px(dr,8)-3,54,70,8,UI_COL_INK,-1,dr);
  }
 }
 d->draw_text_raw(135,54,8,UI_COL_MUTED,-1,"RMSE");
 numberFit(d,num,f.rmse,6,112);
 d->draw_text_clipped(135,63,112,8,UI_COL_INK,-1,num);

 // Row 3 (y=75..91): SSE, df, and optional Lack-of-Fit F/p
 const int df=int(f.used)-int(lab_model::parameterCount(f.model));
 char line1[80],t1[32],t2[32];
 numberFit(d,t1,f.sse,5,54);
 if(std::isfinite(f.f)){
  double pv=NAN;chance::Distribution law;chance::Tails tails{};
  if(law.init(chance::Law::Fisher,f.groups-lab_model::parameterCount(f.model),f.used-f.groups)&&law.tails(f.f,tails))pv=tails.upper;
  numberFit(d,t2,pv,3,42);
  snprintf(line1,sizeof(line1),"SSE=%s  df=%d  LOF p=%s",t1,df,t2);
 }else{
  snprintf(line1,sizeof(line1),"SSE=%s  df=%d",t1,df);
 }
 d->draw_text_clipped(6,79,244,8,UI_COL_SECONDARY,-1,line1);

 // The last line answers a real follow-up question without another screen:
 // which original worksheet row carries the largest included residual?
 if(f.worstRow<b.n){
  char fact[56];
  snprintf(fact,sizeof(fact),UI_TR("Max |residual|: row %u   missing=%u","最大残差：第 %u 行  缺失 %u"),
           unsigned(f.worstRow+1),unsigned(f.missing));
  d->draw_text_clipped(6,UI_Chrome::FullRows::at(5)+2,244,ui_language_zh?12:8,UI_COL_INK,-1,fact);
 }

}
inline void drawFitParamsDetail(UI_Display *d,const Book &b){
 const auto &f=b.analysis;
 using lab_model::Model;
 if(!f.valid){d->draw_text_raw(8,47,12,UI_COL_INK,-1,UI_TR("Invalid domain or fit","数据范围或拟合条件不符"));return;}
 if(!f.originalValid){
  d->draw_text_raw(8,48,12,UI_COL_INK,-1,UI_TR("Original expansion unstable","原坐标展开不稳定"));
  UI_Chrome::descriptionBand(d,UI_TR("Use stable fit graph","可查看稳定拟合图"),nullptr,true);
  return;
 }
 const unsigned p=lab_model::parameterCount(f.model);
 const char *form=f.model==Model::Origin?"y=k*x":f.model==Model::Linear?"y=a*x+b":f.model==Model::Quadratic?"y=a*x^2+b*x+c":f.model==Model::Cubic?"y=a*x^3+b*x^2+c*x+d":f.model==Model::Logarithmic?"y=a*ln(x)+b":f.model==Model::Exponential?"y=A*exp(k*x)":"y=A*x^k";
 d->draw_text_raw(7,17,8,UI_COL_INK,-1,form);
 const char *seNote=f.used<=p?"SE (df=0)":lab_model::logY(f.model)?"SE(A): delta":"SE";
 d->draw_text_raw(150,17,8,UI_COL_MUTED,-1,seNote);
 for(unsigned i=0;i<p;++i){
  unsigned j=lab_model::logY(f.model)?i:p-1-i+lab_model::firstCoeff(f.model);
  int y=datum::MenuMetrics::rowAt(int(i+1));
  UI_Chrome::rowFocus(d,4,y,248,15,b.resultSel==i);
  char label[4]={lab_model::throughOrigin(f.model)?'k':lab_model::logY(f.model)?(i?'k':'A'):char('a'+i),'=',0};
  char value[32],se[32];
  calc_decimal::format(value,f.coeff[j],9);
  if(std::isfinite(f.se[j]))calc_decimal::format(se,f.se[j],7);else strcpy(se,"--");
  d->draw_text_raw(8,y+4,8,UI_COL_INK,-1,label);
  d->draw_text_clipped(27,y+4,119,8,UI_COL_INK,-1,value);
  d->draw_text_clipped(151,y+4,100,8,UI_COL_INK,-1,se);
 }
 UI_Chrome::descriptionBand(d,UI_TR("Arrows pick param; ENTER copy","方向键选参数；ENTER 复制到计算"),nullptr,false);
}
inline void draw(UI_Display *d,const Book &b){
 d->fillBand(0,14,256,98,UI_COL_WHITE);d->setClip(0,14,255,111);
 char text[64];const char *hint="";
 struct Finish{UI_Display*d;const char *&s;~Finish(){d->resetClip();if(*s)UI_Chrome::descriptionBand(d,s,nullptr,false);}} finish{d,hint};

 if(isDatumMenuPage(b.page)){
  drawLightMenu(d,menuForPage(b),b.menuSel);
  return;
 }
 if(b.page==12){
  ColumnSummary q;
  if(!b.summary(q)){hint=UI_TR("No RAM / pending edit","内存不足或未提交");return;}
  static constexpr Bilingual labels[]={LAB_FIXED("n"),LAB_LABEL("Mean","均值"),LAB_FIXED("SD"),LAB_LABEL("Sum","总和"),LAB_FIXED("min"),LAB_FIXED("Q1"),LAB_LABEL("Median","中位数"),LAB_FIXED("Q3"),LAB_FIXED("max")};
  const bool zh=ui_language_zh;
  d->draw_vline(127,16,94,UI_COL_RULE);
  for(unsigned i=0;i<9;++i)summaryCell(d,i<4?0:1,i<4?i:i-4,labels[i].get(zh),summaryValue(q,i),!b.tabFocused&&b.resultSel==i);
  return;
 }
 if(b.page==17){
  const auto &s=*b.columnState;const char *method=s.method==1?"dY/dX":UI_TR("Cumulative trapz","累积梯形积分");
  static constexpr Bilingual labels[]={LAB_LABEL("Method","方法"),LAB_FIXED("X"),LAB_FIXED("Y"),LAB_LABEL("Target","目标"),LAB_LABEL("Pairs","配对"),LAB_LABEL("Missing","缺失")};
  const bool zh=ui_language_zh;
  unsigned pairs=0;for(unsigned i=0;i<b.n;++i)if(std::isfinite(b.value(i,s.srcX))&&std::isfinite(b.value(i,s.srcY)))++pairs;
  for(unsigned i=0;i<6;++i){int y=UI_Chrome::FullRows::at(i);if(i<4)UI_Chrome::rowFocus(d,4,y,248,16,s.field==i);
   d->draw_text_clipped(8,UI_Chrome::baseline(y,16,12),100,12,UI_COL_MUTED,-1,labels[i].get(zh));
   char v[20];const char *show=v;
   if(i==0)show=method;else if(i<4)snprintf(v,sizeof(v),"%c",'A'+(i==1?s.srcX:i==2?s.srcY:s.target));else snprintf(v,sizeof(v),"%u",i==4?pairs:b.n-pairs);
   d->draw_text_clipped(244-d->measure_text_px(show,12),UI_Chrome::baseline(y,16,12),140,12,UI_COL_INK,-1,show);
  }
  if(s.failed){snprintf(text,sizeof(text),UI_TR("Check row %u","检查第%u行"),unsigned(s.failed));hint=text;}
  return;
 }
 if(b.page==19){drawFitParamsDetail(d,b);return;}
 if(b.page==14){residualGraph(d,b);return;}
 if(b.page==1){drawFitDashboard(d,b);return;}
 if(b.page==5){
  const double x=b.row<b.n?b.value(b.row,b.xcol):NAN,y=b.row<b.n?b.value(b.row,b.ycol):NAN,pred=b.analysis.predict(x);
  char xl[]={'X',' ',char('A'+b.xcol),0},yl[]={'Y',' ',char('A'+b.ycol),0};
  line(d,UI_Chrome::FullRows::at(0),xl,x,16);line(d,UI_Chrome::FullRows::at(1),yl,y,16);
  line(d,UI_Chrome::FullRows::at(2),UI_TR("Predicted","预测值"),pred,16);
  line(d,UI_Chrome::FullRows::at(3),UI_TR("Residual","残差"),y-pred,16);
  const bool ex=b.paired(b.row)&&b.isExcluded(b.row);
  hint=ex?UI_TR("Excluded from fit; F3 restore","当前点已排除；F3恢复"):UI_TR("F2 max |e| | F3 exclude/restore","F2峰值 F3排除/恢复");
  return;
 }
 if(b.page==2){
  double vals[]={b.measures.used?b.measures.mean:NAN,b.measures.uA,b.measures.uB,b.measures.combined};
  const char *labels[]={UI_TR("Mean","均值"),"uA","uB","u"};
  for(unsigned i=0;i<4;++i){int y=UI_Chrome::FullRows::at(i);UI_Chrome::rowFocus(d,4,y,248,16,b.resultSel==i);line(d,y,labels[i],vals[i],16);}
  hint=UI_TR("F4 edit Type B uncertainty uB","F4设置B类不确定度uB");
  return;
 }
 if(b.page==15){
  snprintf(text,sizeof(text),UI_TR("Clear %c values and uB?","清空%c列数值与uB？"),'A'+b.col);
  d->draw_text_centered(5,46,246,12,UI_COL_INK,-1,text);
  hint=UI_TR("Other columns kept; undo available","保留其他列，可撤销");return;
 }
 if(b.page==8||b.page==9){
  auto *s=b.columnState;if(!s)return;
  if(b.page==9){
   if(s->method){snprintf(text,sizeof(text),"%c = %s(%c,%c)",'A'+s->target,s->method==1?"dY/dX":"trapz",'A'+s->srcX,'A'+s->srcY);d->draw_text_raw(8,17,12,UI_COL_INK,-1,text);}
   else{char formula[41];const size_t len=strlen(s->formula);if(len>40){memcpy(formula,s->formula,37);strcpy(formula+37,"...");}else strcpy(formula,s->formula);d->draw_text_raw(8,17,8,UI_COL_INK,-1,formula);}
   snprintf(text,sizeof(text),UI_TR("Rows=%u  Missing=%u","行数=%u  缺失=%u"),unsigned(s->previewN),unsigned(s->missing));d->draw_text_raw(8,33,faceFor(text),UI_COL_INK,-1,text);
   unsigned first=0,last=s->previewN;while(first<last&&!std::isfinite(s->preview[first]))++first;while(last>first&&!std::isfinite(s->preview[last-1]))--last;
   if(first<last){for(unsigned i=0;i<2;++i){unsigned r=i?last-1:first;char label[24],v[32];snprintf(label,sizeof(label),"[%u]",r+1);numberFit(d,v,s->preview[r],14,156);d->draw_text_raw(8,51+16*i,8,UI_COL_MUTED,-1,label);d->draw_text_raw(85,51+16*i,8,UI_COL_INK,-1,v);}}
   d->draw_text_raw(8,80,12,UI_COL_INK,-1,s->overwrite?UI_TR("Replace existing column?","覆盖原列？"):UI_TR("Apply new column?","写入新列？"));
   hint=s->method==2?UI_TR("Integral resets at gaps; undo available","缺失处积分重置；可撤销"):UI_TR("uB cleared; undo available","清除uB；可撤销");return;
  }
  UI_Chrome::inputField(d,4,16,248,52,s->formula[0]?1:2);
  char chunk[39];size_t n=strlen(s->formula);
  for(unsigned i=0;i<3&&i*38<n;++i){size_t k=n-i*38;if(k>38)k=38;memcpy(chunk,s->formula+i*38,k);chunk[k]=0;d->draw_text_raw(8,20+i*15,8,UI_COL_INK,-1,chunk);}
  if(!s->formula[0])d->draw_text_raw(8,36,12,UI_COL_MUTED,-1,UI_TR("e.g. (A+B)/2","例：(A+B)/2"));
  if(s->failed){snprintf(text,sizeof(text),UI_TR("Domain at row %u","定义域错误 行%u"),unsigned(s->failed));hint=text;}
  else hint=UI_TR("SH X^2: sqrt | F1-F4: A-D","SH 平方：平方根");
  return;
 }
 if(b.page==4){
  datum::FieldSpec f{UI_TR("Type B uB","B类不确定度"),*b.raw?b.raw:"","0",true,b.fresh,int(strlen(b.raw))};
  datum::FormView::drawForm(d,&f,1,0,0,92,UI_TR("Leave blank to clear uB","留空清除 uB"),false);
  return;
 }
 // Tab 1: Data Table — pragmatic full 6-row spreadsheet utilization.
 d->draw_text_raw(4,16,8,UI_COL_MUTED,-1,"#");
 for(unsigned c=0;c<cols;++c){
  const char role=c==b.xcol?'X':c==b.ycol?'Y':' ';
  char t[5]={char('A'+c),':',role,0};
  const int cx=24+c*58;
  if(role!=' '){
   d->draw_round_rect(cx,14,22,11,UI_COL_BORDER,UI_COL_PILL_BG);
   d->draw_text_raw(cx+2,16,8,UI_COL_INK,-1,t);
  }else d->draw_text_raw(cx+2,16,8,UI_COL_MUTED,-1,t);
 }
 d->draw_hline(4,251,26,UI_COL_RULE);
 unsigned count=visibleRows(b),start=b.row>=count?b.row-count+1:0;
 for(unsigned c=0;c<cols;++c)d->draw_vline(23+c*58,27,27+14*count,UI_COL_RULE);
 for(unsigned j=1;j<=count;++j)d->draw_hline(4,251,27+14*j,UI_COL_RULE);
 for(unsigned j=0;j<count;++j){
  unsigned i=start+j;if(i>b.n||i>=rows)break;
  int y=28+14*j;char num[9];snprintf(num,sizeof(num),"%u",i+1);
  d->draw_text_raw(5,y+1,8,b.isExcluded(i)?UI_COL_INK:UI_COL_HELP,-1,num);
  for(unsigned c=0;c<cols;++c)cell(d,b,i,c,y);
 }
 hint=b.drop?UI_TR("Remove all values in this row?","删除本行所有数值？"):
      b.repeating()?UI_TR("Repeated readings at fixed X","固定X的重复读数"):
      b.atEnd?UI_TR("Table full","表已满"):
      strlen(b.raw)>8?b.raw:"";
}
}
#undef LAB_LABEL
#undef LAB_FIXED
