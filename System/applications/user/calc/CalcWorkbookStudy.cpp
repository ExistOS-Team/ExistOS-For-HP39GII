// Analysis pages consume the same confirmed worksheet; no second data model.
#include "CalcInternal.h"
#include "CalcWorkbookRoutes.h"
#include "CalcLabBookPaint.h"
namespace calc_internal {
static void toggleBookOutlier(CalcState *st, lab_book::Book &b) {
    if (!b.paired(b.row)) { setToast(st, UI_TR("Select a valid XY row","请选择有效XY行")); return; }
    const bool wasEx = b.isExcluded(b.row);
    if (b.toggleExclude(b.row)) {
        setToast(st, wasEx ? UI_TR("Point restored to fit","已恢复该点参与拟合") : UI_TR("Excluded from fit; raw kept","已排除该点，原数据保留"));
    } else {
        setToast(st, UI_TR("Need more points for fit","拟合有效点数不足"));
    }
}

static bool handoffBook(CalcState *st,const char *text,bool raw=false){
    const bool keep=desktopBookSource(st);
    const auto status=handoffStudyText(st,text,0,false,raw);
    if(status!=study::Error::None){handoffFailure(st,status);return false;}
    if(!keep)st->book->page=0;
    return true;
}
void workbookStudyKey(CalcState *st,uint32_t key){
    auto &b=*st->book;auto &ed=st->grid;const bool back=key==KEY_F6;const int digit=keyToDigitIndex(key);
    if(b.page==8){
        auto &f=*b.columnState;
        if(back){f.discardPreview();b.page=3;return;}
        if(key==KEY_F5||key==KEY_ENTER){
            const auto result=b.previewFormula(st->deg_mode);
            if(result==lab_book::Book::Preview::Syntax)setToast(st,UI_TR("Check column formula","检查列公式"));
            else if(result==lab_book::Book::Preview::Domain)setToast(st,UI_TR("Domain error; no rows changed","定义域错误，未改数据"));
            else if(result==lab_book::Book::Preview::Memory)setToast(st,UI_TR("No RAM; no rows changed","内存不足，未改数据"));
            return;
        }
        if(key==KEY_BACKSPACE){size_t n=strlen(f.formula);if(n)f.formula[n-1]=0;f.failed=0;return;}
        const char *t=nullptr;char character[2]={0,0};
        if(key==KEY_F1)t="A";else if(key==KEY_F2)t="B";else if(key==KEY_F3)t="C";else if(key==KEY_F4)t="D";
        else if(digit>=0){character[0]='0'+((digit+1)%10);t=character;}
        else if(key==KEY_DOT)t=".";else if(key==KEY_PLUS)t="+";else if(key==KEY_SUBTRACTION||key==KEY_NEGATIVE)t="-";
        else if(key==KEY_MULTIPLICATION)t="*";else if(key==KEY_DIVISION)t="/";else if(key==KEY_XY)t="^";
        else if(key==KEY_LEFTBRACKET)t="(";else if(key==KEY_RIGHTBRACKET)t=")";
        else if(key==KEY_X2)t=st->shift?"sqrt(":"^2";else if(key==KEY_LN)t=st->shift?"exp(":"ln(";else if(key==KEY_LOG)t="log(";
        else if(key==KEY_SIN)t="sin(";else if(key==KEY_COS)t="cos(";else if(key==KEY_TAN)t="tan(";
        if(t){st->shift=0;f.failed=0;if(!f.append(t))setToast(st,UI_TR("Formula too long","公式过长"));}return;
    }
    // Tab 2: Stats (column summary)
    if(b.page==12){
        if(back){leaveBook(st,ed,b);return;}
        if(key==KEY_F1){b.focus(b.row,(b.col+1)%4);return;}
        if(key==KEY_F2){if(!openBookColumn(st))setToast(st,UI_TR("Need data","需要数据"));return;}
        if(key==KEY_F3){openProbTestForColumn(st,b.col);return;}
        if(key==KEY_F4){b.menuSel=0;b.page=13;return;}
        if(key==KEY_UP && (b.resultSel == 0 || b.resultSel == 4)) { b.savedStatsSel = b.resultSel; b.tabFocused = true; return; }
        if(key==KEY_LEFT||key==KEY_RIGHT){const unsigned k=b.resultSel;b.resultSel=k<4?k+4:(k==8?3:k-4);b.savedStatsSel=b.resultSel;return;}
        if(key==KEY_UP||key==KEY_DOWN){const unsigned base=b.resultSel<4?0:4,count=base?5:4;b.resultSel=base+(b.resultSel-base+(key==KEY_UP?count-1:1))%count;b.savedStatsSel=b.resultSel;return;}
        if(key==KEY_F5||key==KEY_ENTER){
            lab_book::ColumnSummary q;char v[32];
            if(b.summary(q)&&std::isfinite(lab_book::summaryValue(q,b.resultSel))){
                calc_decimal::format(v,lab_book::summaryValue(q,b.resultSel),17);
                if(!strchr(v,'.')&&!strchr(v,'e'))strcat(v,".0");
                if(key==KEY_F5){if(handoffBook(st,v))strcpy(st->clipboard,v);}
                else {strcpy(st->clipboard,v);setToast(st,UI_TR("Copied value","已复制数值"));}
            } else setToast(st,UI_TR("No valid result","无有效结果"));
        }
        return;
    }
    if(b.page==17){
        auto &s=*b.columnState;
        if(back){s.discardPreview();b.page=22;b.menuSel=s.method?s.method-1:0;return;}
        if(key==KEY_UP||key==KEY_DOWN){s.field=(s.field+(key==KEY_UP?3:1))%4;return;}
        if(key==KEY_LEFT||key==KEY_RIGHT){const unsigned d=key==KEY_LEFT?3:1;s.failed=0;
            if(!s.field)s.method=3-s.method;
            else if(s.field==1)s.srcX=(s.srcX+d)%4;else if(s.field==2)s.srcY=(s.srcY+d)%4;else s.target=(s.target+d)%4;
            return;}
        if(digit>=0&&digit<4&&s.field){if(s.field==1)s.srcX=digit;else if(s.field==2)s.srcY=digit;else s.target=digit;s.failed=0;return;}
        if(key==KEY_F5||key==KEY_ENTER){
            using P=lab_book::Book::Preview;auto q=b.previewCalculus([](){return ll_vm_is_key_down(KEY_ON)!=0;});
            if(q==P::Ready){ed.decisionGate=0;return;}
            setToast(st,q==P::Order?UI_TR("X must be strictly monotonic","X须严格单调"):
                q==P::Target?UI_TR("Use distinct X,Y and empty target","X、Y不同，目标须空列"):
                q==P::NoSamples?UI_TR("Need valid paired points","需要有效配对点"):
                q==P::Stopped?UI_TR("Stopped; no rows changed","已停止，未改数据"):
                q==P::Memory?UI_TR("No RAM; no rows changed","内存不足，未改数据"):UI_TR("Range error; no rows changed","超出范围，未改数据"));
        }return;
    }
    if(b.page==4){
        if(back){b.focus(b.row,b.col);b.page=2;return;}
        if(key==KEY_F5||key==KEY_ENTER){double u=NAN;if(*b.raw&&(!study::parseDecimal(b.raw,u)||u<0||!lab_model::admissible(u))){setToast(st,UI_TR("Need nonnegative uB","uB 需非负"));return;}b.ub[b.choice]=u;b.touch();b.focus(b.row,b.col);openBookColumn(st,b.measureGrouped);return;}
        if(study::numericEditKey(key))study::decimal(b.raw,b.fresh,key);
        if(key==KEY_BACKSPACE){b.raw[0]=0;b.fresh=true;}return;
    }
    // Tab 3: Fit Dashboard (Zero-Maze Immediate View)
    if(b.page==1){
        if(back){leaveBook(st,ed,b);return;}
        if(key==KEY_UP){b.tabFocused=true;return;}
        if(b.selection==lab_book::Selection::Unavailable)return;
        if(key==KEY_F1){b.menuSel=b.model;b.page=10;return;}
        if(key==KEY_F2){
            openBookComparison(st,b);
            return;
        }
        if(key==KEY_F3){b.analysis=b.fit();b.resultSel=0;b.page=19;return;}
        if(key==KEY_F4){
            b.analysis=b.fit();
            if(b.chooseResidual()){b.residParent=1;b.page=14;}
            else setToast(st,UI_TR("Need valid fit","需要有效拟合"));
            return;
        }
        if(key==KEY_F5||key==KEY_PLOT){if(plotBook(st))b.page=0;return;}
        return;
    }
    // Parameters & SE detail sheet (+ Calibration F1 & RepFit F2 & ToCalc F5)
    if(b.page==19){
        if(back){b.page=1;return;}
        if(key==KEY_F1||key==KEY_MATH){startBookCalibration(st);return;}
        if(key==KEY_F2||key==KEY_NUM){startBookRepFit(st);return;}
        if(key==KEY_UP||key==KEY_DOWN){
            const unsigned p=lab_model::parameterCount(lab_model::Model(b.model));
            if(p)b.resultSel=(b.resultSel+(key==KEY_UP?p-1:1))%p;
            return;
        }
        if(key==KEY_F5||key==KEY_ENTER){
            if(key==KEY_F5){
                char formula[CALC_EXPR_MAX];unsigned offset=0;
                if(st->shift){strcpy(formula,"fit(x):=");offset=strlen(formula);}
                const bool definition=offset!=0;st->shift=0;
                if(definition&&st->editor.len){setToast(st,UI_TR("Clear Calc draft first","请先处理计算草稿"));return;}
                if(!b.equation(formula+offset,sizeof(formula)-offset))
                    setToast(st,UI_TR("Invalid fit equation","拟合公式无效"));
                else if(handoffBook(st,formula,definition)&&definition)
                    setToast(st,UI_TR("Edit name; ENTER saves function","可改函数名；ENTER保存"));
                return;
            }
            double v=NAN;
            if(b.analysis.originalValid){
                unsigned p=lab_model::parameterCount(lab_model::Model(b.model));
                unsigned i=lab_model::logY(lab_model::Model(b.model))?b.resultSel:p-1-b.resultSel+lab_model::firstCoeff(lab_model::Model(b.model));
                if(i<4)v=b.analysis.coeff[i];
            }
            char val[32];
            if(!b.analysis.valid||!transfer::literal(v,val))setToast(st,UI_TR("Select valid result","请选择有效结果"));
            else handoffBook(st,val);
        }
        return;
    }
    // Residual plot (14) & row-by-row residuals (5) with Gem #3 outlier exclude/restore!
    if(b.page==5||b.page==14){
        const bool plotted=b.page==14;
        if(back){b.page=b.residParent;return;}
        if(key==KEY_F2){if(b.analysis.valid&&b.analysis.worstRow<b.n)b.focus(b.analysis.worstRow,b.ycol);return;}
        if(key==KEY_F3){toggleBookOutlier(st,b);return;}
        if(!plotted&&key==KEY_F1){if(compareBookTheory(st))b.page=0;return;}
        if(key==KEY_F4){
            if(plotted)b.page=5;
            else if(b.chooseResidual())b.page=14;
            else setToast(st,UI_TR("Need valid fit","需要有效拟合"));
            return;
        }
        if(key==KEY_PLOT){if(plotBook(st))b.page=0;return;}
        if(key==KEY_F5){
            double v=b.value(b.row,b.ycol)-b.analysis.predict(b.value(b.row,b.xcol));
            char t[32];
            if(!transfer::literal(v,t))setToast(st,UI_TR("No valid result","无有效结果"));
            else handoffBook(st,t);
            return;
        }
        if(plotted){
            if(key==KEY_UP){if(b.analysis.valid&&b.analysis.worstRow<b.n)b.focus(b.analysis.worstRow,b.ycol);return;}
            if(key==KEY_LEFT)b.chooseResidual(-1);
            if(key==KEY_RIGHT||key==KEY_DOWN)b.chooseResidual(1);
        }else{
            if(key==KEY_UP&&b.row)b.focus(b.row-1,b.col);
            if(key==KEY_DOWN&&b.row+1<b.n)b.focus(b.row+1,b.col);
        }
        return;
    }
    // Uncertainty measurement sheet (page 2)
    if(b.page==2){
        if(back){b.page=12;return;}
        if(key==KEY_F1){if(b.measureGrouped)openBookColumn(st);else{b.analysis=b.fit();b.page=1;b.activeTab=2;b.choice=0;b.resultSel=0;}return;}
        if(key==KEY_F2)openBookColumn(st,true);
        if(key==KEY_F3){openProbTestForColumn(st,b.choice);return;}
        if(key==KEY_F4){b.page=4;b.raw[0]=0;b.fresh=true;if(std::isfinite(b.ub[b.choice]))calc_decimal::format(b.raw,b.ub[b.choice],17);}
        if(key==KEY_UP||key==KEY_DOWN){b.resultSel=(b.resultSel+(key==KEY_UP?3:1))%4;return;}
        if(key==KEY_F5){const auto &m=b.measures;double v=b.resultSel==0?(m.used?m.mean:NAN):b.resultSel==1?m.uA:b.resultSel==2?m.uB:m.combined;char t[32];if(!transfer::literal(v,t))setToast(st,UI_TR("No valid result","无有效结果"));else handoffBook(st,t);}
        return;
    }
}
} // namespace calc_internal
