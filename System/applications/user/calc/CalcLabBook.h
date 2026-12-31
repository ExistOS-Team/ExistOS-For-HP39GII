#pragma once
#include <cstdio>
#include "../workbench/Transfers.h"
#include "CalcLabModel.h"
#include "CalcLabColumn.h"
#include "CalcLabSummary.h"
#include "CalcLabStudy.h"
#include <new>
// One sheet, lazy 16-row blocks, four columns. No row-array stack allocations.
namespace lab_book {
constexpr unsigned rows=256,cols=4,blockRows=16,blocks=16;
enum class Selection : uint8_t { Legacy, Saved, Unavailable };
struct Book {
 // Group by alignment rather than altering the shipping worksheet ABI budget.
 double (*block[blocks])[cols]{};
 double ub[cols]={NAN,NAN,NAN,NAN};
 mutable lab_model::Fit analysis{};
 lab_model::Measure measures{};
 lab_column::State *columnState=nullptr; mutable StudyResults *studyState=nullptr;
 // Last verified archive identity, not a process-local cache revision.
 mutable uint32_t storedGeneration=0,storedCrc=0;
 uint16_t n=0,row=0,repeatRow=rows,revision=0;
 char raw[32]{};
 uint8_t excluded[rows/8]{}; // fit-only mask; never changes observations
 uint8_t col=0,xcol=0,ycol=1,model=0,page=0,choice=0,resultSel=0;
 uint8_t menuSel=0,residParent=1,activeTab=0,savedStatsSel=0;
 bool dirty=false,fresh=true,drop=false,atEnd=false,changed=false,loadBlocked=false,originTagLost=false;
 bool measureGrouped=false,offerY=false,tabFocused=false,editingCell=false;
 // These flags share one byte in the already bounded worksheet header.
 mutable bool fitCached:1,storedId:1;
 Selection selection:2;
 bool selectionDirty:1;
 Book():fitCached(false),storedId(false),selection(Selection::Legacy),selectionDirty(false){}
 Book(const Book&)=delete;Book& operator=(const Book&)=delete;
 ~Book(){clear();delete columnState;delete studyState;}
 bool isExcluded(unsigned r)const{return r<rows&&((excluded[r>>3]>>(r&7u))&1u)!=0;}
 void setExcluded(unsigned r,bool v){if(r>=rows)return;if(v)excluded[r>>3]|=uint8_t(1u<<(r&7u));else excluded[r>>3]&=uint8_t(~(1u<<(r&7u)));}
 void clearExcluded(){memset(excluded,0,sizeof(excluded));}
 unsigned excludedCount()const{
  unsigned c=0;for(unsigned i=0;i<n;++i)if(isExcluded(i))++c;return c;
 }
 void markSelectionEdited(){
  selectionDirty=changed=true;++revision;fitCached=false;
  if(studyState)studyState->compareReady=false;
 }
 bool restoreAllPoints(){
  if(selection!=Selection::Unavailable&&!excludedCount())return false;
  clearExcluded();selection=Selection::Legacy;markSelectionEdited();return true;
 }
 bool toggleExclude(unsigned r){
  if(selection==Selection::Unavailable||r>=n||!paired(r))return false;
  const bool next=!isExcluded(r);
  setExcluded(r,next);
  // Keep mask safe: never leave the active model without enough points.
  const auto test=lab_model::fit(*this,xcol,ycol,lab_model::Model(model));
  if(next&&!test.valid){setExcluded(r,false);return false;}
  markSelectionEdited();analysis=test;fitCached=true;
  return true;
 }
 double unmaskedR2()const{
  if(!excludedCount())return analysis.valid?analysis.r2:NAN;
  if(!ensureStudyState())return lab_model::fit(*this,xcol,ycol,lab_model::Model(model),false,true).r2;
  auto &s=*studyState;
  if(!s.unmaskedReady||s.unmaskedRev!=revision||s.unmaskedModel!=model){
   auto f=lab_model::fit(*this,xcol,ycol,lab_model::Model(model),false,true);
   s.unmaskedR2=f.valid?f.r2:NAN;s.unmaskedReady=true;s.unmaskedRev=revision;s.unmaskedModel=model;
  }
  return s.unmaskedR2;
 }
 void clear(){for(auto &p:block){free(p);p=nullptr;}n=0;clearExcluded();selection=Selection::Legacy;selectionDirty=false;fitCached=false;if(studyState)studyState->compareReady=studyState->summaryReady=studyState->unmaskedReady=false;if(columnState){columnState->discardPreview();columnState->discardUndo();columnState->discardSpectrum();}}
 double value(unsigned r,unsigned c)const{return r<rows&&c<cols&&block[r/blockRows]?block[r/blockRows][r%blockRows][c]:NAN;}
 bool reserve(unsigned r){
  if(r>=rows)return false;auto &p=block[r/blockRows];if(p)return true;
  p=static_cast<double (*)[cols]>(malloc(blockRows*cols*sizeof(double)));if(!p)return false;
  for(unsigned i=0;i<blockRows;++i)for(unsigned c=0;c<cols;++c)p[i][c]=NAN;return true;
 }
 bool set(unsigned r,unsigned c,double v){if(c>=cols||!reserve(r))return false;block[r/blockRows][r%blockRows][c]=v;return true;}
 void touch(bool invalidateUndo=true){++revision;changed=true;fitCached=false;if(studyState)studyState->compareReady=studyState->summaryReady=studyState->unmaskedReady=false;if(columnState){columnState->discardSpectrum();if(invalidateUndo){columnState->discardPreview();columnState->discardUndo();}}}
 // Axis and model choices are saved metadata, but do not modify values.
 // Visiting the same model should not dirty the sheet; a real metadata
 // change must not discard the user's one available column-value undo.
 void selectModel(unsigned v){
  if(v!=model && v<lab_model::modelCount){
   // Changing the displayed model is persistent, not a sample revision.
   // Seven-model comparisons, column summaries and column undo still refer
   // to precisely the same cells, axes and temporary exclusion mask.
   // Origin uses the legacy Linear base byte. When a companion exists,
   // switching between those meanings still needs a new base identity.
   if(selection==Selection::Saved&&
      (v==unsigned(lab_model::Model::Origin)||model==unsigned(lab_model::Model::Origin)))
    selectionDirty=true;
   model=uint8_t(v);changed=true;fitCached=false;
  }
 }
 void setAxisFromColumn(bool independent){
  uint8_t &a=independent?xcol:ycol, &other=independent?ycol:xcol;
  if(a==col)return;
  if(other==col)other=a;
  a=col;touch(false);
 }
 bool replacePair(const CalcStats &s){
  if(!s.n||s.n>24)return false;
  Book tmp;for(unsigned i=0;i<s.n;++i)for(unsigned c=0;c<2;++c)if(!tmp.set(i,c,s.pair[i][c]))return false;
  const bool resetSelection=selection!=Selection::Legacy||selectionDirty||excludedCount();
  clear();selectionDirty=resetSelection;for(unsigned i=0;i<blocks;++i){block[i]=tmp.block[i];tmp.block[i]=nullptr;}
  n=s.n;for(double &b:ub)b=NAN;xcol=0;ycol=1;touch();focus(0,1);return true;
 }
 void focus(unsigned r,unsigned c){
  offerY=false;repeatRow=rows;row=r>=rows?rows-1:r>n?n:r;col=c%cols;dirty=false;fresh=true;drop=false;atEnd=false;
  double v=value(row,col);if(row<n&&std::isfinite(v))calc_decimal::format(raw,v,17);else raw[0]=0;
 }
 bool commit(){
  if(!dirty)return true;
  offerY=false;
  double v;if(!*raw)v=NAN;else if(!study::parseDecimal(raw,v))return false;
  if(!std::isfinite(v)&&!repeating()&&!std::isfinite(value(row,col))){dirty=false;fresh=true;return true;}
  if(!reserve(row))return false;
  if(repeating()&&row==n&&col==ycol)set(row,xcol,value(repeatRow,xcol));
  if(!set(row,col,v))return false;
  if(row==n)++n;touch();fresh=true;dirty=false;return true;
 }
 bool repeating()const{return repeatRow<n;}
 bool startRepeat(){
  if(!commit()||row>=n||!std::isfinite(value(row,xcol)))return false;
  unsigned source=row;bool blank=!std::isfinite(value(row,ycol));if(!blank&&n==rows)return false;
  focus(blank?source:n,ycol);repeatRow=source;return true;
 }
 void advanceRepeat(){unsigned s=repeatRow;if(n<rows){focus(n,ycol);repeatRow=s;}else{focus(rows-1,ycol);atEnd=true;}}
 void leaveRepeat(){if(repeating()){focus(n<rows?n:rows-1,xcol);atEnd=n==rows;offerY=true;}}
 bool insertRow(){
  if(dirty||loadBlocked||n>=rows)return false;
  if(!reserve(n))return false;
  const unsigned at=row<n?row:n;
  for(unsigned i=n;i>at;--i){
   for(unsigned c=0;c<cols;++c)set(i,c,value(i-1,c));
   setExcluded(i,isExcluded(i-1));
  }
  for(unsigned c=0;c<cols;++c)set(at,c,NAN);
  setExcluded(at,false);++n;touch();focus(at,col);return true;
 }
 void erase(){
  if(row<n){for(unsigned i=row+1;i<n;++i){for(unsigned c=0;c<cols;++c)set(i-1,c,value(i,c));setExcluded(i-1,isExcluded(i));}
   --n;for(unsigned c=0;c<cols;++c)set(n,c,NAN);setExcluded(n,false);
   if(n%blockRows==0){free(block[n/blockRows]);block[n/blockRows]=nullptr;}touch();
  }focus(row,col);
 }
 // Stable key order, absent observations last in BOTH directions. Move
 // complete rows only, preserving every bit of the other three columns.
 bool sortColumn(bool ascending){
  if(dirty||loadBlocked||n<2)return false;
  uint8_t order[rows];for(unsigned i=0;i<n;++i)order[i]=uint8_t(i);
  for(unsigned i=1;i<n;++i){
   const uint8_t k=order[i];const double v=value(k,col);unsigned l=0,r=i;
   while(l<r){const unsigned m=(l+r)/2;const double u=value(order[m],col);
    const bool less=std::isfinite(v)&&(!std::isfinite(u)||(ascending?v<u:v>u));
    if(less)r=m;else l=m+1;
   }
   if(l!=i){memmove(order+l+1,order+l,i-l);order[l]=k;}
  }
  unsigned focusRow=row;bool changedOrder=false;
  for(unsigned i=0;i<n;++i){if(order[i]==row)focusRow=i;if(order[i]!=i)changedOrder=true;}
  if(!changedOrder)return true;
  for(unsigned i=0;i<n;i+=blockRows)if(!reserve(i))return false;
  for(unsigned i=0;i<n;++i){
   if(order[i]==i)continue;
   double saved[cols];for(unsigned c=0;c<cols;++c)saved[c]=value(i,c);
   const bool savedEx=isExcluded(i);
   unsigned j=i;while(order[j]!=i){const unsigned k=order[j];
    for(unsigned c=0;c<cols;++c)set(j,c,value(k,c));setExcluded(j,isExcluded(k));order[j]=uint8_t(j);j=k;
   }
   for(unsigned c=0;c<cols;++c)set(j,c,saved[c]);setExcluded(j,savedEx);order[j]=uint8_t(j);
  }
  touch();focus(focusRow,col);return true;
 }
 // All column transactions share one lazy state and one undo buffer.
 __attribute__((noinline)) bool ensureColumnState(){if(!columnState)columnState=new(std::nothrow) lab_column::State{};return columnState;}
 __attribute__((noinline)) bool ensureStudyState()const {if(!studyState)studyState=new(std::nothrow) StudyResults{};return studyState;}
 // Preserve all physical row identities and clear only this column's uB.
 bool clearColumn(){
  if(dirty||loadBlocked||!n||!ensureColumnState())return false;
  auto &s=*columnState;auto *old=static_cast<double*>(malloc(n*sizeof(double)));if(!old)return false;
  for(unsigned i=0;i<n;i+=blockRows)if(!reserve(i)){free(old);return false;}
  for(unsigned i=0;i<n;++i){old[i]=value(i,col);set(i,col,NAN);}
  s.discardPreview();s.discardUndo();s.undo=old;s.undoN=n;s.undoCol=col;s.oldUB=ub[col];ub[col]=NAN;
  touch(false);focus(row,col);return true;
 }
 bool complete()const{
  if(dirty||!n)return false;for(unsigned i=0;i<n;++i)if(!std::isfinite(value(i,xcol))||!std::isfinite(value(i,ycol)))return false;return true;
 }
 bool readReport(CalcStats &s)const{
  if(n>24||!complete())return false;double x[24],y[24];
  for(unsigned i=0;i<n;++i){x[i]=value(i,xcol);y[i]=value(i,ycol);}return calc_stats::summarize(x,y,n,1,s);
 }
 bool report(CalcStats &s){return commit()&&readReport(s);}
 // Read-only render/analysis callers need a few fields, not a 184-byte
 // Fit on every nested UI stack. Dirty cells never expose a stale model.
 __attribute__((noinline)) const lab_model::Fit *currentFit()const {
  if(dirty||selection==Selection::Unavailable)return nullptr;
  if(!fitCached){analysis=lab_model::fit(*this,xcol,ycol,lab_model::Model(model));fitCached=true;}
  return &analysis;
 }
 lab_model::Fit fit()const {const auto *f=currentFit();return f?*f:lab_model::Fit{};}
 __attribute__((noinline)) bool startColumn(bool calculusMode){
  if(loadBlocked||!commit()||!n||!ensureColumnState())return false;
  auto &s=*columnState;s.discardPreview();s.target=col;s.failed=0;s.method=0;
  if(!calculusMode){s.formula[0]=0;page=8;return true;}
  s.srcX=xcol;s.srcY=ycol;s.field=0;menuSel=0;
  if(s.target==s.srcX||s.target==s.srcY)for(unsigned c=0;c<cols;++c)if(c!=s.srcX&&c!=s.srcY){s.target=c;if(emptyColumn(c))break;}
  page=17;return true;
 }
 bool startFormula(){return startColumn(false);}
 bool startCalculus(){return startColumn(true);}
 enum class Preview:uint8_t { Ready,Syntax,Domain,Memory,Order,NoSamples,Stopped,Target };
 bool emptyColumn(unsigned c)const {for(unsigned i=0;i<n;++i)if(std::isfinite(value(i,c)))return false;return c<cols;}
 Preview previewCalculus(bool (*stop)()){
  auto &s=*columnState;s.discardPreview();s.failed=0;s.missing=0;s.overwrite=false;
  if(loadBlocked||dirty||s.srcX==s.srcY||s.target==s.srcX||s.target==s.srcY||!emptyColumn(s.target))return Preview::Target;
  s.preview=static_cast<double*>(malloc(n*sizeof(double)));if(!s.preview)return Preview::Memory;
  unsigned bad=0,missing=0;auto q=calculus(*this,s.srcX,s.srcY,s.method==2,s.preview,bad,missing,stop);
  s.failed=bad;s.missing=missing;
  if(q!=CalculusStatus::Ready){s.discardPreview();return q==CalculusStatus::Order?Preview::Order:q==CalculusStatus::NoSamples?Preview::NoSamples:q==CalculusStatus::Stopped?Preview::Stopped:Preview::Domain;}
  s.previewN=n;s.previewRev=revision;page=9;return Preview::Ready;
 }
 bool compareModels(bool (*stop)()) {
  if(dirty||loadBlocked||selection==Selection::Unavailable||!ensureStudyState())return false;
  if(studyState->compareReady&&studyState->compareRev==revision)return true;
  return compareFits(*this,*studyState,stop);
 }
 bool summary(ColumnSummary &out)const;

 Preview previewFormula(bool deg){
  auto &s=*columnState;s.discardPreview();s.failed=0;s.missing=0;s.overwrite=false;
  lab_column::Program program{};if(!program.compile(s.formula))return Preview::Syntax;
  s.preview=static_cast<double *>(malloc(n*sizeof(double)));if(!s.preview)return Preview::Memory;
  for(unsigned i=0;i<n;++i){
   double v[4];for(unsigned c=0;c<cols;++c)v[c]=value(i,c);
   if(std::isfinite(v[s.target]))s.overwrite=true;
   if(!program.eval(v,deg,s.preview[i])){s.failed=i+1;s.discardPreview();return Preview::Domain;}
   if(std::isnan(s.preview[i]))++s.missing;
  }
  s.previewN=n;s.previewRev=revision;page=9;return Preview::Ready;
 }
 bool applyFormula(){
  if(!columnState)return false;auto &s=*columnState;
  if(loadBlocked||dirty||!s.preview||s.previewN!=n||s.previewRev!=revision||
     (s.method&&(s.target==s.srcX||s.target==s.srcY||!emptyColumn(s.target))))return false;
  for(unsigned i=0;i<n;i+=blockRows)if(!reserve(i))return false;
  s.discardUndo();
  for(unsigned i=0;i<n;++i){double old=value(i,s.target);set(i,s.target,s.preview[i]);s.preview[i]=old;}
  s.undo=s.preview;s.preview=nullptr;s.undoN=n;s.undoCol=s.target;s.oldUB=ub[s.target];ub[s.target]=NAN;
  touch(false);focus(row,s.target);page=0;return true;
 }
 bool undoFormula(){
  if(loadBlocked||dirty||!columnState||!columnState->undo||columnState->undoN!=n)return false;auto &s=*columnState;
  for(unsigned i=0;i<n;++i)set(i,s.undoCol,s.undo[i]);ub[s.undoCol]=s.oldUB;
  unsigned c=s.undoCol;s.discardUndo();touch();focus(row,c);page=0;return true;
 }
 // Plot navigation retains the original worksheet row. Missing pairs are
 // skipped only on the plot, never silently filled or compacted in the sheet.
 bool paired(unsigned i)const{return i<n&&std::isfinite(value(i,xcol))&&std::isfinite(value(i,ycol));}
 bool chooseResidual(int direction=0){
  if(!analysis.valid||!n)return false;
  if(!direction&&paired(row))return true;
  int i=direction?int(row)+direction:0,step=direction<0?-1:1;
  for(;i>=0&&unsigned(i)<n;i+=step)if(paired(unsigned(i))){focus(unsigned(i),ycol);return true;}
  return false;
 }
 bool equation(char *out,size_t cap,unsigned digits=14)const{
  const auto &f=analysis;if(!f.valid||!f.originalValid)return false;
  char a[4][32];for(unsigned i=0;i<4;++i)calc_decimal::format(a[i],f.coeff[i],digits);
  int z=0;using lab_model::Model;
  switch(f.model){
   case Model::Origin:z=snprintf(out,cap,"(%s)*x",a[1]);break;
   case Model::Linear:z=snprintf(out,cap,"(%s)*x+(%s)",a[1],a[0]);break;
   case Model::Quadratic:z=snprintf(out,cap,"(%s)*x^2+(%s)*x+(%s)",a[2],a[1],a[0]);break;
   case Model::Cubic:z=snprintf(out,cap,"(%s)*x^3+(%s)*x^2+(%s)*x+(%s)",a[3],a[2],a[1],a[0]);break;
   case Model::Logarithmic:z=snprintf(out,cap,"(%s)*ln(x)+(%s)",a[1],a[0]);break;
   case Model::Exponential:z=snprintf(out,cap,"(%s)*exp((%s)*x)",a[0],a[1]);break;
   case Model::Power:z=snprintf(out,cap,"(%s)*x^(%s)",a[0],a[1]);break;
  }
  return z>0&&size_t(z)<cap;
 }
 bool shortEquation(char *out,size_t cap)const{
  const auto &f=analysis;if(!f.valid||!f.originalValid)return false;
  char a[4][32];for(unsigned i=0;i<4;++i)calc_decimal::format(a[i],f.coeff[i],5);
  auto sign=[](const char *s,char *dst){if(s[0]=='-')snprintf(dst,36,"- %s",s+1);else snprintf(dst,36,"+ %s",s);};
  char b0[36],b1[36],b2[36];sign(a[0],b0);sign(a[1],b1);sign(a[2],b2);
  int z=0;using lab_model::Model;
  switch(f.model){
   case Model::Origin:z=snprintf(out,cap,"y = %s*x",a[1]);break;
   case Model::Linear:z=snprintf(out,cap,"y = %s*x %s",a[1],b0);break;
   case Model::Quadratic:z=snprintf(out,cap,"y = %s*x^2 %s*x %s",a[2],b1,b0);break;
   case Model::Cubic:z=snprintf(out,cap,"y = %s*x^3 %s*x^2 %s*x %s",a[3],b2,b1,b0);break;
   case Model::Logarithmic:z=snprintf(out,cap,"y = %s*ln(x) %s",a[1],b0);break;
   case Model::Exponential:z=snprintf(out,cap,"y = %s*exp(%s*x)",a[0],a[1]);break;
   case Model::Power:z=snprintf(out,cap,"y = %s*x^(%s)",a[0],a[1]);break;
  }
  return z>0&&size_t(z)<cap;
 }
 // The foreground UI is the only writer. The caller must present and
 // approve a staged Python column. NaN means missing, not numeric zero.
 // Never overwrite observations, truncate the existing sheet, or touch disk.
 bool importEmptyColumn(unsigned c,const double *v,unsigned count){
  if(c>=cols||!v||!count||count>rows||dirty||loadBlocked)return false;
  for(unsigned i=0;i<n;++i)if(std::isfinite(value(i,c)))return false;
  bool any=false;
  for(unsigned i=0;i<count;++i){if(!std::isfinite(v[i])&&!std::isnan(v[i]))return false;any|=std::isfinite(v[i]);}
  if(!any)return false;
  for(unsigned i=0;i<count;i+=blockRows)if(!reserve(i))return false;
  for(unsigned i=0;i<count;++i)set(i,c,v[i]);
  if(count>n)n=count;ub[c]=NAN;touch();focus(0,c);page=0;return true;
 }
 // Three-column RK4 report, explicit new sheet only. Publish only after
 // every row has been validated and allocated. D remains genuinely empty.
 bool acceptsFreshTable()const{return !n&&!dirty&&!editingCell&&!changed&&!loadBlocked;}
 // Ownership moves only after a complete temporary table has been validated.
 void takeFreshTable(Book &tmp,unsigned dependent=1){
  clear();for(unsigned i=0;i<blocks;++i){block[i]=tmp.block[i];tmp.block[i]=nullptr;}
  n=tmp.n;tmp.n=0;originTagLost=false;xcol=0;ycol=dependent;model=0;for(double &u:ub)u=NAN;
  touch();focus(0,0);page=activeTab=0;
 }
 bool importODE(const float samples[3][24],unsigned count){
  if(n||dirty||loadBlocked||!samples||!count||count>24)return false;
  Book tmp;
  for(unsigned i=0;i<count;++i)for(unsigned c=0;c<3;++c){
   if(!std::isfinite(samples[c][i])||!tmp.set(i,c,samples[c][i]))return false;
  }
  tmp.n=count;takeFreshTable(tmp);return true;
 }
 bool copyColumn(transfer::Clip &out,unsigned c){
  if(!commit()||!n)return false;char buf[sizeof(transfer::Clip)],t[32];size_t pos=0;buf[pos++]='[';
  for(unsigned i=0;i<n;++i){double v=value(i,c);if(!std::isfinite(v))return false;calc_decimal::format(t,v,17);size_t k=strlen(t);if(pos+k+3>sizeof(buf))return false;if(i)buf[pos++]=',';memcpy(buf+pos,t,k);pos+=k;}
  buf[pos++]=']';buf[pos]=0;strcpy(out,buf);return true;
 }
};
static_assert(sizeof(void*)==4 ? sizeof(Book)<504 : (sizeof(void*)==8 && sizeof(Book)<=512),
              "lazy worksheet header; separate ILP32 and LP64 ceilings");
// Same five-number convention as native List: nearest-rank Q1/Q3,
// midpoint median. Missing cells ignored; sample SD needs n>=2.
inline bool columnSummary(const Book &b,unsigned c,ColumnSummary &out){
 out=ColumnSummary{};if(c>=cols||b.dirty)return false;
 if(!b.n)return true;
 auto *v=static_cast<double*>(malloc(b.n*sizeof(double)));if(!v)return false;
 for(unsigned i=0;i<b.n;++i){
  const double x=b.value(i,c);if(std::isfinite(x))v[out.n++]=x;else ++out.missing;
 }
 describe(v,out);free(v);return true;
}
inline bool Book::summary(ColumnSummary &out)const{
 if(dirty||loadBlocked)return false;
 if(!ensureStudyState())return columnSummary(*this,col,out);
 auto &s=*studyState;
 if(!s.summaryReady||s.summaryRev!=revision||s.summaryCol!=col){
  if(!columnSummary(*this,col,s.summary))return false;s.summaryReady=true;s.summaryRev=revision;s.summaryCol=col;
 }
 out=s.summary;return true;
}
inline double summaryValue(const ColumnSummary &s,unsigned i){
 switch(i){case 0:return s.n;case 1:return s.mean;case 2:return s.sd;case 3:return s.sum;case 4:return s.low;case 5:return s.q1;case 6:return s.median;case 7:return s.q3;case 8:return s.high;default:return NAN;}
}
} // namespace lab_book

namespace lab_model {
inline Fit fit(const lab_book::Book &b,unsigned x,unsigned y,Model m,bool details,bool ignoreMask) {
 static_assert(lab_book::rows==256 && lab_book::cols==4 && lab_book::blockRows==16, "fit block view");
 ObservationView view;view.n=b.n;view.mask=b.excluded;
 for(unsigned k=0;k<(b.n+15u)/16u;++k)view.block[k]=b.block[k];
 return fit(view,x,y,m,details,ignoreMask);
}
} // namespace lab_model
