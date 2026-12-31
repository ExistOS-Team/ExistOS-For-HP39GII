// Explicit Sheet-to-tool bindings. Do not substitute a similarly named column,
// the first function, or the last engine's state for an unresolved reference.
#include "SheetApp.h"
#include <stdlib.h>
#include <stdio.h>

namespace sheet {
static const char *const fitNames[] = {"linear","quad","cubic","log","exp","power","origin"};
static const char *const tests[] = {"one","welch","paired","anova"};
static int match(const char *s, const char *const *names, int count) {
    for (int i=0;i<count;i++) if (!strcmp(s,names[i])) return i;
    return -1;
}
static bool stopped() { return ll_vm_is_key_down(KEY_ON); }

static int columnRef(const Book &b,const char *name) {
    for (int c=0;c<b.width;c++) if (!strcmp(b.column[c],name)) return c;
    int i=b.find(name);
    return i>=0 && b.rule[i].kind()==Column ? int(MaxCols)+i : -1;
}
const char *App::studyName(int ref) const {
    return ref<0?"-":ref<int(MaxCols)?b->column[ref]:b->rule[ref-MaxCols].name;
}
void App::adoptStudyFit() {
    // A changed model becomes the strip's explicit saved binding only when
    // the user adopts it. A preview or cancel must not change the workbook.
    b->change(false); // other tool results may reference the previous fit
    b->fit = {fitSum.coeff[1],fitSum.coeff[0],fitSum.coeff[2],fitSum.coeff[3],
              fitSum.r2,fitSum.rmse,fitSum.used,fitSum.model,1};
    if(out>=0 && out<b->count && b->rule[out].kind()==Strip) {
        auto &r=b->rule[out];
        snprintf(r.expr,sizeof r.expr,"fit:%s,%s,%s",fitNames[fitSum.model],studyName(studyX),studyName(studyY));
        b->rules=fingerprint(*b);
        r.value=fitSum.r2;
    }
    dirty=true;
}
static double rowValue(Program &p,const Book &b,unsigned row, int ref) {
    if (ref<0) return NAN;
    if (ref<int(MaxCols)) return b.cellAt(row,unsigned(ref));
    auto v=p.values[ref-MaxCols];
    return v.usable()?v.n:NAN;
}
bool App::updateStudy(StripEngine engine) {
    fitSum={};
    probStat=probP=probDf=NAN;
    if (engine==EngFft) test=fftAmp=NAN;
    if (studyX<0 || !b->rows) return false;
    const bool pair=engine!=EngProb || probKindSel!=0;
    if (pair && (studyY<0 || studyY==studyX)) return false;
    // Use the existing native raw-column bridge without the expression VM.
    const auto testKind=uint8_t(probKindSel==3?4:probKindSel);
    if (studyX<int(MaxCols) && studyY<int(MaxCols)) {
        if (engine==EngFit) return fitModel(*b,studyX,studyY,fitModelSel,fitSum);
        if (engine==EngProb) return probTest(*b,testKind,studyX,studyY<0?0:studyY,nullMean,probStat,probP,probDf,stopped);
        return fftPeakEx(*b,studyX,studyY,fftWinSel,test,fftAmp,stopped);
    }
    // Computed columns are materialised only on explicit analysis, in their
    // own rows. Never reuse the cursor row as a sample or write into Data.
    auto *rows=static_cast<double (*)[4]>(calloc(b->rows,sizeof(double[4])));
    if (!rows) return false;
    bool ok=true;
    p.update(*b,b->cursor.row);
    for (unsigned r=0;r<b->rows;r++) {
        if (stopped()) {ok=false;break;}
        if (b->excludedAt(r)) {rows[r][0]=rows[r][1]=NAN;continue;}
        p.moveRow(*b,r);
        rows[r][0]=rowValue(p,*b,r,studyX);
        rows[r][1]=rowValue(p,*b,r,studyY);
    }
    p.moveRow(*b,b->cursor.row);
    if (ok && engine==EngFit) ok=fitModelBridge(b->rows,rows,0,1,b->excluded,-1,fitModelSel,fitSum);
    else if (ok && engine==EngProb) ok=probTestBridge(b->rows,rows,b->excluded,testKind,0,1,nullMean,probStat,probP,probDf);
    else if (ok) ok=fftPeakBridgeEx(b->rows,rows,0,1,b->excluded,fftWinSel,test,fftAmp);
    free(rows);
    return ok;
}
void App::openStudy(const StripSpec &sp) {
    auto e=sp.engine;
    bool isProb=e==EngProb;
    int k=e==EngFit?match(sp.sub,fitNames,7):isProb?match(sp.sub,tests,4):0;
    if (k<0) {problem(UI_TR("Unknown analysis", "未知分析类型"));return;}
    const unsigned cols=isProb && k==0?1:2;
    nullMean=0;
    if (sp.argCount<cols || (sp.argCount>cols &&
        !(isProb && k!=3 && sp.argCount==cols+1 && number(sp.args[cols],nullMean)))) {
        problem(UI_TR("Check column names / arguments","请检查列名或参数"));return;
    }
    studyX=columnRef(*b,sp.args[0]); studyY=cols==1?-1:columnRef(*b,sp.args[1]);
    if (studyX<0 || (cols==2 && (studyY<0 || studyY==studyX))) {
        problem(UI_TR("Missing or repeated column","数据列不存在或重复"));return;
    }
    fitModelSel=e==EngFit?uint8_t(k):0;
    probKindSel=isProb?uint8_t(k):0;
    fftWinSel=0; out=b->cursor.focus;
    bool ok=updateStudy(e);
    if (e==EngFft && !ok) {
        problem(UI_TR("Need 8..256 uniform samples","需要 8..256 均匀样本"));return;
    }
    mode=e==EngFit?FitModelView:isProb?ProbView:FftView;
}

void App::openUncertainty(const StripSpec &spec) {
    out = b->cursor.focus;
    auto status = uncertainty(*b,p,spec,b->cursor.row,uncertaintyResult,stopped);
    if (status != UncOK) {
        const char *msg = status == UncSpec ? UI_TR("Use uncert:Y,2,X=uX","格式 uncert:Y,2,X=uX")
          : status == UncUnit ? UI_TR("Input and u units must match","输入与标准不确定度单位不同")
          : status == UncDependent ? UI_TR("Inputs must be independent","输入须相互独立")
          : status == UncRange ? UI_TR("Outside domain at +/-u","正负标准不确定度超出范围")
          : status == UncUnstable ? UI_TR("Derivative unstable","数值导数不稳定")
          : status == UncStopped ? UI_TR("Stopped / original kept","已停止，保留原页")
          : UI_TR("Check scalar inputs and u >= 0","检查标量输入及 u >= 0");
        problem(msg);
        return;
    }
    uncertaintyDetail = false;
    mode = UncertaintyView;
}
void App::insertUncertainty() {
    auto source = [&](int slot) -> int {
        if (strlen(b->rule[slot].name) >= 11)
            return -1;
        char name[12];
        snprintf(name,sizeof name,"u%s",b->rule[slot].name);
        int k=b->find(name);
        return k>=0 && (b->rule[k].kind()==Param || b->rule[k].kind()==Calc) &&
               !strcmp(b->rule[k].unit,b->rule[slot].unit) ? k : -1;
    };
    int target=b->cursor.focus;
    if (target<0 || target>=b->count || b->rule[target].kind()!=Calc ||
        p.external[target] || p.rowDependent[target]) {
        problem(UI_TR("Select the output Calc row","请先选择输出计算行"));
        return;
    }
    uint64_t deps=ruleDependencies(*b,p,unsigned(target)), chosen=0;
    // Avoid matching the uncertainty source itself as an independent input.
    uint64_t sources=0;
    for (unsigned i=0;i<b->count;++i) if ((deps>>i)&1u) {
        if (b->rule[i].kind()!=Param && b->rule[i].kind()!=Calc) continue;
        int k=source(i);
        if (k>=0) sources|=uint64_t(1)<<k;
    }
    Rule r{};
    r.setKind(Strip);
    r.value=NAN;
    unsigned ord=1;
    for (;ord<=Slots;++ord) {
        snprintf(r.name,sizeof r.name,"U%u",ord);
        if (b->find(r.name)<0) {
            bool collision=false;
            for (int c=0;c<b->width;++c)
                collision|=!strcmp(r.name,b->column[c]);
            if (!collision) break;
        }
    }
    int n=snprintf(r.expr,sizeof r.expr,"uncert:%s,2",b->rule[target].name);
    unsigned count=0;
    for (unsigned i=0;i<b->count;++i) {
        if (!((deps>>i)&1u) || ((sources>>i)&1u) ||
            (b->rule[i].kind()!=Param && b->rule[i].kind()!=Calc) ||
            p.external[i] || p.rowDependent[i]) continue;
        int k=source(i);
        if (k<0) continue;
        if (count>=4 || n<0 || size_t(n)>=sizeof r.expr) {
            problem(UI_TR("Max 4 inputs; use PC Studio","最多四项输入，可用电脑编辑"));
            return;
        }
        chosen|=uint64_t(1)<<i;
        int len=snprintf(r.expr+n,sizeof r.expr-size_t(n),",%s=%s",b->rule[i].name,b->rule[k].name);
        if (len<0 || size_t(len)>=sizeof r.expr-size_t(n)) {
            problem(UI_TR("Descriptor too long","活块表达式过长"));return;
        }
        n+=len;++count;
    }
    if (!count) {
        problem(UI_TR("Add u<Name> in matching units","添加同单位 u<参数名>"));
        return;
    }
    for (unsigned i=0;i<b->count;++i)
        if (((chosen>>i)&1u) && (ruleDependencies(*b,p,i)&chosen)) {
            problem(UI_TR("Inputs must be independent","输入须相互独立"));return;
        }
    if (ord>Slots || !b->addRule(b->count,r)) {
        problem(UI_TR("Page full","页已满"));return;
    }
    p.compile(*b);
    dirty=true;
    cancel();
    p.update(*b, b->cursor.row);
    engine();
}

bool App::openSolver(const StripSpec &sp) {
    if (!((sp.argCount==4 && !sp.hasRange) || (sp.argCount==2 && sp.hasRange))
        || !identifier(sp.args[1])) return false;
    if (sp.hasRange) {lo=sp.lo;hi=sp.hi;}
    else if (!number(sp.args[2],lo) || !number(sp.args[3],hi)) return false;
    if (!(hi>lo) || !isfinite(hi-lo)) return false;
    in=findParam(*b,sp.args[1]); out=b->cursor.focus;
    // A named bound parameter can be adopted; free x stores a scalar in the
    // Solve strip. Accept no arbitrary unmatched names masquerading as x.
    if (in<0 && strcmp(sp.args[1],"x")) return false;
    if (in>=0) {
        double l,h;
        if (b->getParamBounds(unsigned(in),l,h)) {lo=fmax(lo,l);hi=fmin(hi,h);}
        if (!(hi>lo)) return false;
    }
    const char *eq=sp.args[0],*sep=strchr(eq,'=');
    if (!sep || sep==eq || !sep[1] || strchr(sep+1,'=')) return false;
    auto &r=b->rule[out];
    // Consumers of a scalar Solve row (including f(Root)) must not become
    // invalid just because the preview evaluator morphs its owner into a
    // one-argument function. Park only its downstream graph as external,
    // so a circular equation cannot accidentally use an old stored answer.
    uint64_t downstream=uint64_t(1)<<out;
    for (int k=0;k<b->count;k++) {
        int j=p.order[k]; if (p.deps[j]&downstream) downstream|=uint64_t(1)<<j;
    }
    downstream&=~(uint64_t(1)<<out);
    uint8_t previous[Slots];
    for (uint64_t m=downstream; m; m&=m-1) {
        int j=__builtin_ctzll(m); previous[j]=b->rule[j].kindRaw; b->rule[j].setKind(Strip);
    }
    Rule original=r;
    int n=snprintf(r.expr,sizeof r.expr,"(%s)-(%.*s)",sep+1,int(sep-eq),eq);
    bool ok=n>0 && unsigned(n)<sizeof r.expr;
    r.setKind(in<0?Fn:Calc);
    r.aux=in<0?1:0;
    if (ok) ok=!p.compile(*b) && !p.external[out];
    if (ok) {
        p.update(*b,b->cursor.row);
        ok=in<0 ? findRoots(*b,p,out,lo,hi,answers,stopped,b->cursor.row)>0
                : goal(*b,p,in,out,0,lo,hi,answers,stopped,b->cursor.row);
    }
    r=original;
    for (uint64_t m=downstream;m;m&=m-1) {int j=__builtin_ctzll(m);b->rule[j].kindRaw=previous[j];}
    p.compile(*b); p.update(*b,b->cursor.row);
    copy(solverVar,sp.args[1]);
    if (!ok) return false;
    branch=0;mode=Branches;return true;
}

bool App::makeCas(CasOp op) {
    if (!casStrip) return buildCasQuery(*b,in,op,"x",draft);
    StripSpec sp{};
    if (!parseStrip(b->rule[b->cursor.focus].expr,sp) || sp.engine!=EngCas ||
        sp.argCount<1 || sp.argCount>2) return false;
    return buildCasQueryExpr(*b,sp.args[0],op,sp.argCount==2?sp.args[1]:"x",draft);
}

bool App::nativeExpr(const char *raw,bool surface,char (&expr)[96]) const {
    static const char *const allowed[]={"sin","cos","tan","asin","acos","atan","exp","sqrt","ln","log10","abs","sinh","cosh","tanh"};
    // In the native graph there is no Sheet variable environment. Copy
    // finite scalar values, not unbound names that a different app may own.
    size_t n=0;
    for (Token t{};;raw=t.end) {
        t.scan(raw);
        if (t.type==Token::End) break;
        if (t.type==Token::Bad || t.end<=t.start) return false;
        const char *str=t.start;
        size_t len=size_t(t.end-t.start);
        char value[32],wrapped[36];
        if (t.type==Token::Literal) {
            calc_decimal::format(value,t.value,17);
            str=value;len=strlen(str);
        } else if (t.type==Token::Name && strcmp(t.name,"x") &&
                   !(surface && !strcmp(t.name,"y")) && strcmp(t.name,"pi") && strcmp(t.name,"e")) {
            int i=b->find(t.name);
            if (i>=0) {
                const auto v=p.values[i];
                if ((b->rule[i].kind()!=Param && b->rule[i].kind()!=Calc) || !v.usable() || !isfinite(v.n)) return false;
                calc_decimal::format(value,v.n,17);snprintf(wrapped,sizeof wrapped,"(%s)",value);
                str=wrapped;len=strlen(str);
            } else if (match(t.name,allowed,int(sizeof allowed/sizeof allowed[0]))<0) return false;
        }
        if (len>=sizeof(expr)-n) return false;
        memcpy(expr+n,str,len);n+=len;
    }
    expr[n]=0;return n!=0;
}
static double scaleTo(const char *u, const char *type) {
    if (!strcmp(type,"R"))
        return !strcmp(u,"kOhm")?1.:!strcmp(u,"Ohm")?0.001:!strcmp(u,"MOhm")?1000.:NAN;
    if (!strcmp(type,"C"))
        return !strcmp(u,"nF")?1.:!strcmp(u,"pF")?0.001:!strcmp(u,"uF")?1000.:!strcmp(u,"F")?1e9:NAN;
    return !strcmp(u,"Hz")||!strcmp(u,"bps")?1.:!strcmp(u,"kHz")||!strcmp(u,"kbps")?1e3:
           !strcmp(u,"MHz")?1e6:!strcmp(u,"GHz")?1e9:NAN;
}
static double freqValue(const Book &b,const char *field) {
    double n;
    if (number(field,n)) return n;
    int i=findParam(b,field);
    return i<0?NAN:b.rule[i].value*scaleTo(b.rule[i].unit,"Hz");
}
void App::openCircuit(const StripSpec &sp) {
    if (!strcmp(sp.sub,"uart") && (sp.argCount==2 || sp.argCount==3)) {
        double f=freqValue(*b,sp.args[0]), baud=freqValue(*b,sp.args[1]), sample=16;
        int i=findParam(*b,sp.argCount==3?sp.args[2]:"sample");
        if (i>=0) sample=b->rule[i].value;
        else if (sp.argCount==3 && !number(sp.args[2],sample)) sample=NAN;
        if (!(f>0 && baud>0 && sample>=1 && sample==floor(sample))) {problem(UI_TR("Check clock / baud","请检查时钟和波特率"));return;}
        double div=round(f/(sample*baud));
        if (!(div>=1 && div<=16777215)) {problem(UI_TR("Invalid divider","无有效分频值"));return;}
        low=div;test=f/(sample*div);high=(test/baud-1)*100;
        if (!isfinite(test) || !isfinite(high)) {problem(UI_TR("Domain error","计算越界"));return;}
        resultDetail=1;out=b->cursor.focus;mode=ResultView;return;
    }
    bool e=!strcmp(sp.sub,"e24"), bode=!strcmp(sp.sub,"bode");
    if (!(e || bode) || (bode && sp.argCount<2) || sp.argCount<1 || sp.argCount>3) {
        problem(UI_TR("Check circuit operation","请检查电路类型和参数"));return;
    }
    int r=findParam(*b,sp.args[0]),c=sp.argCount>=2?findParam(*b,sp.args[1]):-1;
    double rk=r>=0?scaleTo(b->rule[r].unit,"R"):NAN;
    double R=r>=0?rk*b->rule[r].value:NAN;
    double C=c>=0?scaleTo(b->rule[c].unit,"C")*b->rule[c].value:NAN;
    if (!(R>0) || !isfinite(R) || (sp.argCount>=2 && (!(C>0) || !isfinite(C)))) {
        problem(UI_TR("Check R/C names and units","请检查电阻电容名称和单位"));return;
    }
    const char *fName=findParam(*b,"fc_target")>=0?"fc_target":findParam(*b,"freq")>=0?"freq":"1000";
    targetFc=freqValue(*b,sp.argCount==3?sp.args[2]:fName);
    if (!(targetFc>0) || !isfinite(targetFc)) {problem(UI_TR("Check frequency","请检查频率"));return;}
    if (bode) {
        test=rcGainAt(R,C,targetFc);
        if (!isfinite(test)) {problem(UI_TR("Domain error","计算越界"));return;}
        resultDetail=2;out=b->cursor.focus;mode=ResultView;return;
    }
    bool ok=c>=0?e24MatchFc(targetFc,C,e24Sug):e24MatchOhm(R*1000.,e24Sug);
    if (!ok || !e24Sug.hasSingle) {problem(UI_TR("No E24 match","无可用 E24 匹配"));return;}
    in=r;e24Scale=rk;was=R;test=e24Sug.single/1000.;mode=E24View;
}
} // namespace sheet
