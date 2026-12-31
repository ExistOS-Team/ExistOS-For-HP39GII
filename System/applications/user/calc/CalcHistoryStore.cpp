#include "CalcInternal.h"
#include "CalcHistoryCodec.h"

namespace calc_internal {
static const CalcStoragePaths CALC_HIST_EXPANDED = {
    "/history5.txt", "/history5.bak", nullptr
};
static const CalcStoragePaths CALC_HIST_FILES = {
    "/calc_history.txt", "/calc_history.bak", "/calc_history.tmp"
};

// History pool lifecycle, load/save transactions. Record grammar is owned by CalcHistoryCodec.
/* ============================================================================
 * History Management & Persistence (/calc_history.txt)
 * ============================================================================ */

void histEnsureVisible(CalcState *st) {
    if (st == NULL) return;
    const int visible=st->natural ? 3 : CALC_HIST_VISIBLE;
    int max_scroll = st->hist_count - visible;
    if (max_scroll < 0) max_scroll = 0;
    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        if (st->hist_focus < st->hist_scroll) {
            st->hist_scroll = st->hist_focus;
        } else if (st->hist_focus >= st->hist_scroll + visible) {
            st->hist_scroll = st->hist_focus - visible + 1;
        }
    } else {
        st->hist_scroll = max_scroll;
    }
    if (st->hist_scroll < 0) st->hist_scroll = 0;
    if (st->hist_scroll > max_scroll) st->hist_scroll = max_scroll;
}

// Never revive an older answer on a failed/cancelled request, deletion or
// reload. The view follows the newest physical card through index moves.
void retireResultView(CalcState *st) {
    if (st->hist_count<=0) return;
    auto &last=st->hist[st->hist_count-1];
    // A taller secondary view must not permanently enlarge an archived card.
    if (last.view!=CalcHistoryText::View::Archived && last.layout_inner_w > 0 &&
        st->live_layout.height>last.layout.primary.height) last.layout_inner_w=0;
    st->live_layout={};
    if (last.canPage()) st->dirty_mask|=CALC_DIRTY_SOFT;
    last.view=CalcHistoryText::View::Archived;
    st->live_matrix="";
    st->live_shape=0;
    if (st->hist_focus>=0 || st->popup==POPUP_PRETTY) st->dirty_mask|=CALC_DIRTY_SOFT;
}

bool histAppend(CalcState *st, const char *expr, const char *res,
                       const char *alternate, bool is_error, bool is_approx, bool restored,
                       MatrixPreview matrix, uint8_t matrix_digits) {
    if (!st || !expr || !res) return false;
    const bool live=matrix==MatrixPreview::Ready || matrix==MatrixPreview::Paged;
    if (strlen(res)>=CALC_HIST_RES_MAX) {
        res="Result too large";
        alternate=nullptr;
        is_error=true;
    }
    const bool ready=live && !restored && alternate && *alternate;
    const char *view=alternate;
    if(live)alternate=nullptr;
    auto fields=st->hist.fields(expr,res,alternate);
    if(!st->hist.prepare(st->hist_count,fields))return false;
    if(!restored)retireResultView(st);
    if(live) {
        if(ready)st->live_matrix=view;
        else matrix=MatrixPreview::None;
    }
    while (!st->hist.fits(st->hist_count,fields)) {
        st->hist.erase(0,st->hist_count--);
        if (st->popup == POPUP_PRETTY) {
            if (st->pretty_hist_idx > 0) --st->pretty_hist_idx;
            else {
                st->pretty_pan_x = st->pretty_pan_y = 0;
                st->pretty_bounds = {};
            }
        }
        if (st->hist_focus > 0) st->hist_focus--;
    }
    CalcHistEntry *e=&st->hist.append(st->hist_count++,expr,res,alternate,fields);
    e->matrix=matrix;
    e->matrix_digits=matrix_digits;
    e->is_error = is_error;
    e->is_approx = is_approx;
    e->view = (is_error && !ready) || restored ? CalcHistoryText::View::Archived : CalcHistoryText::View::Original;
    e->layout_inner_w = 0;
    e->equation_label = 0;
    if (!restored) {
        if (st->hist_focus <= 0) st->hist_hscroll = 0;
        histEnsureVisible(st);
    }
    return true;
}

static bool parseHistoryLine(CalcState *st, char *line, bool nonAscii) {
    if(!st)return false;
    history_card::Fields fields{};
    const auto record=history_card::decode(line,fields);
    if(record!=history_card::Record::Valid)return record==history_card::Record::Blank;
    const char *expr=fields.expr,*res=fields.result,*alternate=fields.alternate;
    // The line reader strips CR and splits LF; the decoder rejects tabs
    // within fields. Plain ASCII needs only the same normalization-size
    // validation, without three temporary string copies.
    if(!nonAscii){
        const size_t n=strlen(res);
        if(strlen(expr)>=CALC_HIST_EXPR_MAX || n>=CALC_HIST_RES_MAX ||
           strlen(alternate)>=CALC_CONVERSION_MAX ||
           (*alternate && n>=CALC_CONVERSION_MAX))return false;
        return histAppend(st,expr,res,alternate,fields.error,fields.approximate,true);
    }
    /* Repair any legacy UTF-8 math bytes (e.g. π = 0xCF 0x80) stored in older history files */
    char norm_expr[CALC_HIST_EXPR_MAX];
    char norm_res[CALC_HIST_RES_MAX];
    char norm_alt[CALC_CONVERSION_MAX];
    bool truncated = false;
    calcNormalizeMathUtf8(expr, norm_expr, sizeof(norm_expr), &truncated);
    if (truncated || !norm_expr[0]) return false;
    calcNormalizeMathUtf8(res, norm_res, sizeof(norm_res), &truncated);
    if (truncated || !norm_res[0]) return false;
    calcNormalizeMathUtf8(alternate, norm_alt, sizeof(norm_alt), &truncated);
    if (truncated || (*norm_alt && strlen(norm_res) >= CALC_CONVERSION_MAX)) return false;

    return histAppend(st,norm_expr,norm_res,norm_alt,fields.error,fields.approximate,true);
}

struct HistoryReader {
    CalcState *st;
    char *line;
    size_t len;
    bool bad;
    bool nonAscii;

    static void consume(void *user, const char *data, size_t n) {
        auto &r = *static_cast<HistoryReader *>(user);
        if (!data) {
            r.st->hist.clear();
            r.st->hist_count = 0;
            r.bad = false;
            r.nonAscii = false;
            r.len = 0;
            return;
        }
        for (size_t i = 0; i < n && !r.bad; ++i) {
            char c = data[i];
            if (c == '\n') {
                if (r.len) {
                    r.line[r.len] = 0;
                    if (!parseHistoryLine(r.st, r.line, r.nonAscii)) r.bad = true;
                    r.nonAscii = false;
                    r.len = 0;
                }
            } else if (c != '\r') {
                if (!c || r.len + 1 >= CALC_HIST_LINE_MAX) r.bad = true;
                else {
                    r.line[r.len++] = c;
                    r.nonAscii |= static_cast<unsigned char>(c) >= 0x80U;
                }
            }
        }
    }
};

void loadHistory(CalcState *st) {
    if (st->history_loaded) return;
    st->history_loaded = true;
    // A cold shortcut can reach an exact calculation from a live Desk or
    // Grid. Never borrow its modal union. Use the existing scratch lease
    // (or a bounded heap buffer) only on that exceptional transition.
    const size_t scratchSize = sizeof(st->history_io);
    char *lease = st->popup == POPUP_NONE ? nullptr :
        static_cast<char*>(SystemTryBorrowCasBuffer(scratchSize));
    char *chunk = st->popup == POPUP_NONE ? st->history_io :
        lease ? lease : static_cast<char*>(malloc(scratchSize));
    if (!chunk) {
        st->history_read_failed = true;
        setToast(st, UI_TR("History read failed - session only","历史读取失败，仅本次"));
        return;
    }
    FIL file{};
    chunk[0] = 0;
    static_assert(sizeof(st->vars_list) >= CALC_HIST_LINE_MAX + 1024,
                  "history startup scratch");
    HistoryReader reader{st, chunk + 1024, 0, false, false};
    const CalcStorageReader stream{chunk, 1024, &reader, HistoryReader::consume};
    auto read=[&](const CalcStoragePaths &paths,size_t limit) {
        HistoryReader::consume(&reader,nullptr,0);
        auto status=calcStorageStream(&file,paths,limit,stream);
        if (status==CalcLoadStatus::Loaded && reader.len)
            HistoryReader::consume(&reader,"\n",1);
        return reader.bad ? CalcLoadStatus::Failed : status;
    };
    auto status=CalcLoadStatus::Failed;
    bool expanded_unavailable=false;
    if (SystemFSIsMounted()) {
        status=read(CALC_HIST_EXPANDED,CALC_HIST_FILE_MAX);
        st->history_expanded=status!=CalcLoadStatus::Missing;
        expanded_unavailable=status==CalcLoadStatus::Failed;
        if (status!=CalcLoadStatus::Loaded) status=read(CALC_HIST_FILES,CALC_HIST_FILE_LEGACY);
    }
    if (chunk == st->history_io) st->vars_list.count = 0;
    else if (lease) SystemReleaseCasStack();
    else free(chunk);
    if (status==CalcLoadStatus::Failed) {
        st->hist.clear();
        st->hist_count=0;
    }
    st->history_read_failed=expanded_unavailable || status==CalcLoadStatus::Failed;
    if (st->history_read_failed)
        setToast(st, expanded_unavailable ? UI_TR("Expanded history unavailable - session only","扩展历史不可用，仅本次") :
                                           UI_TR("History read failed - session only","历史读取失败，仅本次"));
    st->history_dirty = false;
    st->hist_focus = -1;
    histEnsureVisible(st);
}

void saveHistory(CalcState *st) {
    if (!st->history_dirty || st->history_read_failed || !SystemFSIsMounted()) return;
    // Each field's previous NUL becomes its TAB; add the mode and LF.
    const size_t length=st->hist.occupied()+2U*st->hist_count;
    if (length > CALC_HIST_FILE_MAX) return;
    // Only after CalcEngine::stop has synchronously retired the worker.
    // The shared stack lease is nonblocking. A competing owner keeps its
    // lease and we fall back to the previous heap allocation.
    // The active popup may still own the union during park/shutdown.
    // Keep comparison scratch with the serialized snapshot, not in it.
    const size_t bytes = length + 1 + 1024;
    char *lease = (char *)SystemTryBorrowCasBuffer(bytes);
    char *buf = lease ? lease : (char *)malloc(bytes);
    if (!buf) return;
    char *p = buf;
    auto field = [&](const char *src) {
        *p++ = '\t';
        for (; *src; ++src) {
            char c = *src;
            *p++ = c == '\t' || c == '\r' || c == '\n' ? ' ' : c;
        }
    };
    for (int i = 0; i < st->hist_count; ++i) {
        const CalcHistEntry &e = st->hist[i];
        *p++ = e.is_error ? '!' : (e.is_approx ? 'A' : 'E');
        field(e.expr);
        field(e.result);
        const char *alt = e.savedAlternate();
        if (*alt) field(alt);
        *p++ = '\n';
    }
    FIL file{};
    const bool expanded=st->history_expanded || st->hist_count>CALC_HIST_LEGACY;
    if (size_t(p-buf)==length && calcStorageSave(&file,expanded ? CALC_HIST_EXPANDED : CALC_HIST_FILES,buf,length,
                        expanded ? CALC_HIST_FILE_MAX : CALC_HIST_FILE_LEGACY,buf+length+1,1024)) {
        st->history_dirty=false;
        st->history_expanded=expanded;
    }
    if (lease) SystemReleaseCasStack();
    else free(buf);
}

} // namespace calc_internal
