#include "hp39_mpy.h"

#include <stdint.h>
#include <math.h>
#include <string.h>

#include "py/compile.h"
#include "py/gc.h"
#include "py/runtime.h"
#include "py/cstack.h"
#include "shared/runtime/gchelper.h"
#include "shared/readline/readline.h"

#define VM_BUDGET 1000000u
#define STACK_LIMIT (12u * 1024u)

static struct {
    void *ctx;
    void (*out)(void *, const char *, size_t);
    int (*poll)(void *);
    int (*read_line)(void *, char *, size_t);
    int (*show_data)(void *, const double *, const double *, size_t);
    int (*read_column)(void *,unsigned,unsigned,double *);
    int (*stage_column)(void *,unsigned,const double *,size_t);
    int (*read_matrix)(void *,unsigned,double *,unsigned *,unsigned *);
    int (*stage_matrix)(void *,unsigned,const double *,unsigned,unsigned);
    unsigned remaining;
    const char *stop;
    bool active;
#ifdef HP39_VM_QSTR_HINT
    uint8_t map_slot[16];
#endif
} runner;

#ifdef HP39_VM_QSTR_HINT
mp_map_elem_t *hp39_map_uncached(mp_map_t *, mp_obj_t, mp_map_lookup_kind_t);

// Indexed only by interned-string ID. A hint is an integer, never a map,
// key, value or arena pointer, and is checked against the current table.
// A collision, rehash or deletion is a miss unless the key is still there.
// This saves a software remainder on hits, unlike a slot % alloc cache.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"), optimize("O2")))
#endif
mp_map_elem_t *mp_map_lookup(mp_map_t *map, mp_obj_t index, mp_map_lookup_kind_t kind) {
    if (mp_obj_is_qstr(index) && kind <= MP_MAP_LOOKUP_ADD_IF_NOT_FOUND &&
        map->all_keys_are_qstrs && !map->is_ordered && !map->is_fixed) {
        const size_t id = MP_OBJ_QSTR_VALUE(index) % sizeof(runner.map_slot);
        const size_t pos = runner.map_slot[id];
        if (pos < map->alloc && map->table[pos].key == index) {
            return map->table + pos;
        }
        mp_map_elem_t *found = hp39_map_uncached(map, index, kind);
        if (found) {
            // Insertion can change map->table. Use the post-lookup base;
            // a slot above 255 is valid, but cannot fit in the hint.
            size_t off = found - map->table;
            if (off <= UINT8_MAX) {
                runner.map_slot[id] = (uint8_t)off;
            }
        }
        return found;
    }
    return hp39_map_uncached(map, index, kind);
}
#endif

void mp_hal_stdout_tx_strn_cooked(const char *s, size_t len) {
    if (runner.out) {
        runner.out(runner.ctx, s, len);
    }
}

void hp39_mpy_checkpoint(void) {
    if (runner.remaining == 0) {
        runner.stop = "Execution budget exhausted.\n";
        nlr_jump_abort();
    }
    --runner.remaining;
    int action = runner.poll ? runner.poll(runner.ctx) : 0;
    if (action >= 2) {
        runner.stop = "Execution stopped.\n";
        nlr_jump_abort();
    }
    if (action == 1) {
        /* Use the VM's preallocated exception, even with a full heap. */
        mp_sched_keyboard_interrupt();
        mp_handle_pending(MP_HANDLE_PENDING_CALLBACKS_AND_EXCEPTIONS);
    }
}

// modbuiltins.c prints the prompt and creates the Python str. Only the
// foreground application consumes keys. Escape aborts the whole VM, even
// if a script wraps input() in a broad except clause.
int hp39_mpy_readline(vstr_t *line, const char *prompt) {
    (void)prompt;
    char buf[HP39_MPY_INPUT_MAX];
    hp39_mpy_checkpoint();
    int n = runner.read_line ? runner.read_line(runner.ctx, buf, sizeof(buf)) : -1;
    if (n < 0) mp_hal_stdout_tx_strn_cooked("\n", 1);
    if (n == -1) return CHAR_CTRL_D;
    if (n < 0 || (size_t)n > sizeof(buf)) {
        runner.stop = "Execution stopped.\n";
        nlr_jump_abort();
    }
    hp39_mpy_checkpoint();
    vstr_add_strn(line, buf, (size_t)n);
    if (n) mp_hal_stdout_tx_strn_cooked(buf, (size_t)n);
    mp_hal_stdout_tx_strn_cooked("\n", 1);
    return 0;
}

// Accept only built-in data types: no iterators, conversions via user code,
// references into the GC arena, commands, file paths or Calc slot names.
static mp_obj_t hp39_show_data(size_t argc, const mp_obj_t *argv) {
    hp39_mpy_checkpoint();
    double values[2][HP39_MPY_ROWS];
    size_t rows = 0;
    for (size_t j = 0; j < argc; ++j) {
        mp_obj_t *items;
        size_t n;
        mp_obj_get_array(argv[j], &n, &items);
        if (!n || n > HP39_MPY_ROWS || (j && n != rows)) {
            mp_raise_ValueError(MP_ERROR_TEXT("expected 1..24 rows, same length"));
        }
        rows = n;
        for (size_t i = 0; i < n; ++i) {
            mp_obj_t item = items[i];
            bool integer = mp_obj_is_int(item);
            if (!integer && !mp_obj_is_float(item)) {
                mp_raise_TypeError(MP_ERROR_TEXT("expected int or float"));
            }
            double x = mp_obj_get_float(item);
            // Strictly less than 2^53: an adjacent, out-of-range integer can
            // itself round to 2^53. Floats explicitly request approximation.
            if (integer && fabs(x) >= 9007199254740992.0) {
                mp_raise_msg(&mp_type_OverflowError, MP_ERROR_TEXT("need abs(int) < 2**53"));
            }
            if (!isfinite(x)) {
                mp_raise_ValueError(MP_ERROR_TEXT("expected finite numbers"));
            }
            values[j][i] = x;
        }
    }
    if (!runner.show_data) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("data view disabled"));
    }
    if (!runner.show_data(runner.ctx, values[0], argc == 2 ? values[1] : NULL, rows)) {
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("data view allocation"));
    }
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(hp39_show_data_obj, 1, 2, hp39_show_data);

static unsigned worksheet_column(mp_obj_t arg) {
    if (!mp_obj_is_str(arg)) mp_raise_TypeError(MP_ERROR_TEXT("column must be A..D"));
    size_t n;const char *c=mp_obj_str_get_data(arg,&n);
    if(n!=1||*c<'A'||*c>'D')mp_raise_ValueError(MP_ERROR_TEXT("column must be A..D"));
    return (unsigned)(*c-'A');
}

// The read callback is restricted to the immutable worksheet already
// parked by Calc. No disk fallback, CAS calls, VM pointers or cell writes.
static mp_obj_t hp39_data_col(mp_obj_t column) {
    hp39_mpy_checkpoint();
    const unsigned c=worksheet_column(column);
    const int n=runner.read_column?runner.read_column(runner.ctx,c,0,NULL):-1;
    if(n<0||n>(int)HP39_MPY_COLUMN_ROWS)mp_raise_msg(&mp_type_RuntimeError,MP_ERROR_TEXT("open Data and finish cell edit first"));
    mp_obj_t list=mp_obj_new_list((size_t)n,NULL);
    mp_obj_t *items;size_t count;mp_obj_get_array(list,&count,&items);
    for(size_t i=0;i<count;++i)items[i]=mp_const_none; // valid GC roots
    for(size_t i=0;i<count;++i){
        if (!(i&31))hp39_mpy_checkpoint();
        double v;
        if(!runner.read_column(runner.ctx,c,(unsigned)i,&v))
            mp_raise_msg(&mp_type_RuntimeError,MP_ERROR_TEXT("worksheet unavailable"));
        if(isfinite(v))items[i]=mp_obj_new_float_from_d(v);
    }
    return list;
}
MP_DEFINE_CONST_FUN_OBJ_1(hp39_data_col_obj,hp39_data_col);

// Both native numeric destinations share the same finite real / exact
// integer guard. Missing worksheet cells are handled by the column caller.
static double transfer_number(mp_obj_t item){
    const bool integer=mp_obj_is_int(item);
    if(!integer&&!mp_obj_is_float(item))mp_raise_TypeError(MP_ERROR_TEXT("expected real int or float"));
    const double x=mp_obj_get_float(item);
    if(integer&&fabs(x)>=9007199254740992.0)mp_raise_msg(&mp_type_OverflowError,MP_ERROR_TEXT("need abs(int) < 2**53"));
    if(!isfinite(x))mp_raise_ValueError(MP_ERROR_TEXT("expected finite numbers"));
    return x;
}
// A successful return means staged for review, NOT imported. Last successful
// call wins. The foreground discards on error/stop; only its explicit
// confirmation after showing the target may change an empty native column.
static mp_obj_t hp39_write_col(mp_obj_t column,mp_obj_t sequence) {
    hp39_mpy_checkpoint();
    const unsigned c=worksheet_column(column);size_t n;mp_obj_t *items;
    mp_obj_get_array(sequence,&n,&items);
    if(!n||n>HP39_MPY_COLUMN_ROWS)mp_raise_ValueError(MP_ERROR_TEXT("expected 1..256 rows"));
    if(!runner.stage_column)mp_raise_msg(&mp_type_RuntimeError,MP_ERROR_TEXT("worksheet transfer disabled"));
    // Pre-validate every element before allocating GC scratch so exceptions
    // never leave temporary blocks stranded in the 16-24 KiB GC heap.
    bool any=false;
    for(size_t i=0;i<n;++i){
        if(!(i&31))hp39_mpy_checkpoint();
        if(items[i]==mp_const_none)continue;
        (void)transfer_number(items[i]);any=true;
    }
    if(!any)mp_raise_ValueError(MP_ERROR_TEXT("need a finite observation"));
    double *v=m_new(double,n);
    for(size_t i=0;i<n;++i){
        v[i]=(items[i]==mp_const_none)?NAN:mp_obj_get_float(items[i]);
    }
    if(!runner.stage_column(runner.ctx,c,v,n)){m_del(double,v,n);mp_raise_msg(&mp_type_MemoryError,MP_ERROR_TEXT("column staging allocation"));}
    m_del(double,v,n);
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_2(hp39_write_col_obj,hp39_write_col);


static unsigned matrix_slot(mp_obj_t arg) {
    if(!mp_obj_is_str(arg))mp_raise_TypeError(MP_ERROR_TEXT("matrix must be M1..M9"));
    size_t n;const char *s=mp_obj_str_get_data(arg,&n);
    if(n!=2||s[0]!='M'||s[1]<'1'||s[1]>'9')mp_raise_ValueError(MP_ERROR_TEXT("matrix must be M1..M9"));
    return (unsigned)(s[1]-'1');
}
static mp_obj_t hp39_matrix_get(mp_obj_t name){
    hp39_mpy_checkpoint();
    double values[25];unsigned rows=0,cols=0;
    if(!runner.read_matrix||!runner.read_matrix(runner.ctx,matrix_slot(name),values,&rows,&cols))
        mp_raise_msg(&mp_type_RuntimeError,MP_ERROR_TEXT("select matrix source before Run"));
    if(!rows||!cols||rows>5||cols>5)mp_raise_ValueError(MP_ERROR_TEXT("bad matrix shape"));
    mp_obj_t mat=mp_obj_new_list(0,NULL);
    for(unsigned r=0;r<rows;++r){
        mp_obj_t row=mp_obj_new_list(0,NULL);
        for(unsigned c=0;c<cols;++c)mp_obj_list_append(row,mp_obj_new_float_from_d(values[r*cols+c]));
        mp_obj_list_append(mat,row);
    }
    return mat;
}
MP_DEFINE_CONST_FUN_OBJ_1(hp39_matrix_get_obj,hp39_matrix_get);

static mp_obj_t hp39_matrix_set(mp_obj_t name,mp_obj_t sequence){
    hp39_mpy_checkpoint();
    const unsigned slot=matrix_slot(name);
    if(!runner.stage_matrix)mp_raise_msg(&mp_type_RuntimeError,MP_ERROR_TEXT("matrix transfer unavailable"));
    size_t rows,cols=0;mp_obj_t *items;
    mp_obj_get_array(sequence,&rows,&items);
    if(!rows||rows>5)mp_raise_ValueError(MP_ERROR_TEXT("need 1..5 rows"));
    double values[25];
    for(size_t r=0;r<rows;++r){
        size_t n;mp_obj_t *cells;
        mp_obj_get_array(items[r],&n,&cells);
        if(!n||n>5||(cols&&cols!=n))mp_raise_ValueError(MP_ERROR_TEXT("need rectangular 1..5 columns"));
        cols=n;
        for(size_t c=0;c<cols;++c){
            values[r*cols+c]=transfer_number(cells[c]);
        }
    }
    if(!runner.stage_matrix(runner.ctx,slot,values,rows,cols))mp_raise_msg(&mp_type_MemoryError,MP_ERROR_TEXT("matrix staging allocation"));
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_2(hp39_matrix_set_obj,hp39_matrix_set);

__attribute__((weak)) int hp39_sci_native_fit_w(const double *xs, const double *ys, const double *ws,
                                                size_t n, int model_id,
                                                double out_coeff[4], unsigned *out_ncoeff,
                                                double *out_r2, double *out_rmse) {
    (void)xs; (void)ys; (void)ws; (void)n; (void)model_id; (void)out_coeff; (void)out_ncoeff; (void)out_r2; (void)out_rmse;
    return -3;
}
__attribute__((weak)) int hp39_sci_native_fft_w(const double *xs, size_t n, int win_id, double *out_mag) {
    (void)xs; (void)n; (void)win_id; (void)out_mag;
    return -3;
}
__attribute__((weak)) int hp39_sci_poly_roots(const double *coeffs, size_t n,
                                              double *out_re, double *out_im, size_t *out_deg) {
    (void)coeffs; (void)n; (void)out_re; (void)out_im; (void)out_deg;
    return -3;
}
__attribute__((weak)) int hp39_sci_send_calc(const char *expr, size_t len) {
    (void)expr; (void)len;
    return -3;
}

static int parse_fit_model(mp_obj_t obj) {
    if (mp_obj_is_int(obj)) {
        mp_int_t v = mp_obj_get_int(obj);
        if (v >= 0 && v <= 6) return (int)v;
        mp_raise_ValueError(MP_ERROR_TEXT("model must be 0..6"));
    }
    if (!mp_obj_is_str(obj)) mp_raise_TypeError(MP_ERROR_TEXT("model must be str or int"));
    size_t len = 0;
    const char *s = mp_obj_str_get_data(obj, &len);
    static const char *const names[7] = {"lin", "quad", "cubic", "log", "exp", "pow", "origin"};
    for (int i = 0; i < 7; ++i) {
        if (strlen(names[i]) == len && memcmp(s, names[i], len) == 0) return i;
    }
    mp_raise_ValueError(MP_ERROR_TEXT("unknown fit model"));
}

static int parse_fft_window(mp_obj_t obj) {
    if (mp_obj_is_int(obj)) {
        mp_int_t v = mp_obj_get_int(obj);
        if (v >= 0 && v <= 2) return (int)v;
        mp_raise_ValueError(MP_ERROR_TEXT("window must be 0..2"));
    }
    if (!mp_obj_is_str(obj)) mp_raise_TypeError(MP_ERROR_TEXT("window must be str or int"));
    size_t len = 0;
    const char *s = mp_obj_str_get_data(obj, &len);
    static const char *const names[3] = {"rect", "hann", "hamming"};
    for (int i = 0; i < 3; ++i) {
        if (strlen(names[i]) == len && memcmp(s, names[i], len) == 0) return i;
    }
    mp_raise_ValueError(MP_ERROR_TEXT("unknown fft window"));
}

static mp_obj_t hp39_native_fit(size_t argc, const mp_obj_t *argv) {
    hp39_mpy_checkpoint();
    size_t nx = 0, ny = 0, nw = 0;
    mp_obj_t *ix = NULL, *iy = NULL, *iw = NULL;
    mp_obj_get_array(argv[0], &nx, &ix);
    mp_obj_get_array(argv[1], &ny, &iy);
    if (nx != ny || nx < 1 || nx > 256) {
        mp_raise_ValueError(MP_ERROR_TEXT("need 1..256 matching points"));
    }
    int model = (argc >= 3 && argv[2] != mp_const_none) ? parse_fit_model(argv[2]) : 0;
    bool has_w = (argc >= 4 && argv[3] != mp_const_none);
    if (has_w) {
        mp_obj_get_array(argv[3], &nw, &iw);
        if (nw != nx) mp_raise_ValueError(MP_ERROR_TEXT("weights length mismatch"));
    }
    // Pre-validate all inputs before allocating temporary GC buffers.
    for (size_t i = 0; i < nx; ++i) {
        (void)transfer_number(ix[i]);
        (void)transfer_number(iy[i]);
        if (has_w) {
            double wv = transfer_number(iw[i]);
            if (!(wv > 0.0)) mp_raise_ValueError(MP_ERROR_TEXT("weights must be positive"));
        }
    }
    double *xs = m_new(double, nx);
    double *ys = m_new(double, nx);
    double *ws = has_w ? m_new(double, nx) : NULL;
    for (size_t i = 0; i < nx; ++i) {
        xs[i] = mp_obj_get_float(ix[i]);
        ys[i] = mp_obj_get_float(iy[i]);
        if (ws) ws[i] = mp_obj_get_float(iw[i]);
    }
    double coeff[4] = {0}, r2 = 0.0, rmse = 0.0;
    unsigned ncoeff = 0;
    int rc = hp39_sci_native_fit_w(xs, ys, ws, nx, model, coeff, &ncoeff, &r2, &rmse);
    if (ws) m_del(double, ws, nx);
    m_del(double, ys, nx);
    m_del(double, xs, nx);
    if (rc == -3) mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("native_fit unavailable"));
    if (rc != 0) mp_raise_ValueError(MP_ERROR_TEXT("fit failed"));
    mp_obj_t clist = mp_obj_new_list(ncoeff, NULL);
    mp_obj_t *citems; size_t ccnt;
    mp_obj_get_array(clist, &ccnt, &citems);
    for (size_t i = 0; i < ccnt; ++i) citems[i] = mp_obj_new_float_from_d(coeff[i]);
    mp_obj_t tup[3] = {clist, mp_obj_new_float_from_d(r2), mp_obj_new_float_from_d(rmse)};
    return mp_obj_new_tuple(3, tup);
}
MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(hp39_native_fit_obj, 2, 4, hp39_native_fit);

static mp_obj_t hp39_native_fft(size_t argc, const mp_obj_t *argv) {
    hp39_mpy_checkpoint();
    size_t n = 0;
    mp_obj_t *items = NULL;
    mp_obj_get_array(argv[0], &n, &items);
    if (n < 8 || n > 256 || (n & (n - 1))) {
        mp_raise_ValueError(MP_ERROR_TEXT("need power-of-2 length 8..256"));
    }
    int win = (argc >= 2 && argv[1] != mp_const_none) ? parse_fft_window(argv[1]) : 0;
    // Pre-validate all inputs before allocating temporary GC buffers.
    for (size_t i = 0; i < n; ++i) (void)transfer_number(items[i]);
    double *xs = m_new(double, n);
    for (size_t i = 0; i < n; ++i) xs[i] = mp_obj_get_float(items[i]);
    size_t bins = n / 2 + 1;
    double *mag = m_new(double, bins);
    int rc = hp39_sci_native_fft_w(xs, n, win, mag);
    m_del(double, xs, n);
    if (rc == -3) { m_del(double, mag, bins); mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("native_fft unavailable")); }
    if (rc == -2) { m_del(double, mag, bins); mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("fft memory")); }
    if (rc != 0) { m_del(double, mag, bins); mp_raise_ValueError(MP_ERROR_TEXT("fft failed")); }
    mp_obj_t out = mp_obj_new_list(bins, NULL);
    mp_obj_t *oitems; size_t ocnt;
    mp_obj_get_array(out, &ocnt, &oitems);
    for (size_t i = 0; i < ocnt; ++i) oitems[i] = mp_obj_new_float_from_d(mag[i]);
    m_del(double, mag, bins);
    return out;
}
MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(hp39_native_fft_obj, 1, 2, hp39_native_fft);

static mp_obj_t hp39_poly_roots(mp_obj_t seq) {
    hp39_mpy_checkpoint();
    size_t n = 0;
    mp_obj_t *items = NULL;
    mp_obj_get_array(seq, &n, &items);
    if (n < 2 || n > 17) mp_raise_ValueError(MP_ERROR_TEXT("need 2..17 coefficients"));
    double coeffs[17], re[16], im[16];
    for (size_t i = 0; i < n; ++i) coeffs[i] = transfer_number(items[i]);
    size_t deg = 0;
    int rc = hp39_sci_poly_roots(coeffs, n, re, im, &deg);
    if (rc == -3) mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("poly_roots unavailable"));
    if (rc == -2) mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("poly_roots memory"));
    if (rc != 0) mp_raise_ValueError(MP_ERROR_TEXT("poly_roots failed"));
    mp_obj_t out = mp_obj_new_list(deg, NULL);
    mp_obj_t *oitems; size_t ocnt;
    mp_obj_get_array(out, &ocnt, &oitems);
    for (size_t i = 0; i < ocnt; ++i) {
        if (fabs(im[i]) <= 1e-10 * fmax(1.0, fabs(re[i]))) {
            oitems[i] = mp_obj_new_float_from_d(re[i]);
        } else {
            mp_obj_t pair[2] = {mp_obj_new_float_from_d(re[i]), mp_obj_new_float_from_d(im[i])};
            oitems[i] = mp_obj_new_tuple(2, pair);
        }
    }
    return out;
}
MP_DEFINE_CONST_FUN_OBJ_1(hp39_poly_roots_obj, hp39_poly_roots);

static mp_obj_t hp39_send_calc(mp_obj_t obj) {
    hp39_mpy_checkpoint();
    if (!mp_obj_is_str(obj)) mp_raise_TypeError(MP_ERROR_TEXT("expected str"));
    size_t len = 0;
    const char *s = mp_obj_str_get_data(obj, &len);
    int rc = hp39_sci_send_calc(s, len);
    if (rc == -3) mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("send_calc unavailable"));
    if (rc != 0) mp_raise_ValueError(MP_ERROR_TEXT("invalid expression"));
    return mp_const_true;
}
MP_DEFINE_CONST_FUN_OBJ_1(hp39_send_calc_obj, hp39_send_calc);

void gc_collect(void) {
    gc_collect_start();
    gc_helper_collect_regs_and_stack();
    gc_collect_end();
}

void nlr_jump_fail(void *val) {
    (void)val;
    /* Every entry is protected. Reaching this means runtime corruption, not
     * a recoverable script exception. Do not continue on a damaged stack. */
    __builtin_trap();
}

static void print_exception(void *exc, unsigned *error_line) {
    nlr_buf_t guard;
    if (nlr_push(&guard) == 0) {
        mp_obj_t obj = MP_OBJ_FROM_PTR(exc);
        if (error_line && mp_obj_is_exception_instance(obj)) {
            // v1.28: (file, line, block) triples, innermost first; see
            // mp_obj_print_exception. Ignore generated code and user text.
            size_t n, *frames;
            mp_obj_exception_get_traceback(obj, &n, &frames);
            if (n >= 3 && n % 3 == 0 && frames[0] == MP_QSTR__lt_stdin_gt_
                && frames[1] <= HP39_MPY_SOURCE_MAX) {
                *error_line = (unsigned)frames[1];
            }
        }
        mp_obj_print_exception(&mp_plat_print, obj);
        nlr_pop();
    } else {
        static const char text[] = "Python exception (unable to display traceback).\n";
        mp_hal_stdout_tx_strn_cooked(text, sizeof(text) - 1);
    }
}

int hp39_mpy_run_transfer(const char *src, size_t len, void *heap, size_t bytes, void *ctx,
                 void (*out)(void *, const char *, size_t), int (*poll)(void *),
                 int (*read_line)(void *, char *, size_t),
                 int (*show_data)(void *, const double *, const double *, size_t),
                 unsigned *error_line,
                 int (*read_column)(void *,unsigned,unsigned,double *),
                 int (*stage_column)(void *,unsigned,const double *,size_t),
                 int (*read_matrix)(void *,unsigned,double *,unsigned *,unsigned *),
                 int (*stage_matrix)(void *,unsigned,const double *,unsigned,unsigned)) {
    if (error_line) *error_line = 0;
    if (!src || !heap || len > HP39_MPY_SOURCE_MAX || bytes < 16u * 1024u ||
        bytes > 24u * 1024u || ((uintptr_t)heap & 7u) || runner.active) {
        return -1;
    }
    int stack_top;
    nlr_buf_t nlr;
    runner.active = true;
    runner.ctx = ctx;
    runner.out = out;
    runner.poll = poll;
    runner.read_line = read_line;
    runner.show_data = show_data;
    runner.read_column = read_column;runner.stage_column = stage_column;
    runner.read_matrix=read_matrix;runner.stage_matrix=stage_matrix;
    runner.remaining = VM_BUDGET;
    memset(&mp_state_ctx, 0, sizeof(mp_state_ctx));
    mp_cstack_init_with_top(&stack_top, STACK_LIMIT);
    gc_init(heap, (uint8_t *)heap + bytes);

    int result;
    if (nlr_push(&nlr) == 0) {
        mp_init();
        mp_store_global(qstr_from_str("native_fit"), MP_OBJ_FROM_PTR(&hp39_native_fit_obj));
        mp_store_global(qstr_from_str("native_fft"), MP_OBJ_FROM_PTR(&hp39_native_fft_obj));
        mp_store_global(qstr_from_str("poly_roots"), MP_OBJ_FROM_PTR(&hp39_poly_roots_obj));
        mp_store_global(qstr_from_str("send_calc"), MP_OBJ_FROM_PTR(&hp39_send_calc_obj));
        MP_STATE_VM(nlr_abort) = &nlr;
        hp39_mpy_checkpoint();
        mp_lexer_t *lex = mp_lexer_new_from_str_len(MP_QSTR__lt_stdin_gt_, src, len, 0);
        qstr source_name = lex->source_name;
        mp_parse_tree_t tree = mp_parse(lex, MP_PARSE_FILE_INPUT);
        mp_call_function_0(mp_compile(&tree, source_name, false));
        mp_deinit();
        nlr_pop();
        result = 0;
    } else {
        if (runner.stop) {
            mp_hal_stdout_tx_strn_cooked(runner.stop, strlen(runner.stop));
            result = 2;
        } else {
            print_exception(nlr.ret_val, error_line);
            result = 1;
        }
        mp_deinit();
    }
    memset(&mp_state_ctx, 0, sizeof(mp_state_ctx));
    memset(&runner, 0, sizeof(runner));
    return result;
}

int hp39_mpy_run_columns(const char *src,size_t len,void *heap,size_t bytes,void *ctx,
                 void (*out)(void *,const char *,size_t),int (*poll)(void *),
                 int (*read_line)(void *,char *,size_t),
                 int (*show_data)(void *,const double *,const double *,size_t),
                 unsigned *error_line,
                 int (*read_column)(void *,unsigned,unsigned,double *),
                 int (*stage_column)(void *,unsigned,const double *,size_t)){
    return hp39_mpy_run_transfer(src,len,heap,bytes,ctx,out,poll,read_line,show_data,error_line,read_column,stage_column,NULL,NULL);
}

// Preserve the original entry point and host test ABI.
int hp39_mpy_run(const char *src,size_t len,void *heap,size_t bytes,void *ctx,
                 void (*out)(void *,const char *,size_t),int (*poll)(void *),
                 int (*read_line)(void *,char *,size_t),
                 int (*show_data)(void *,const double *,const double *,size_t),
                 unsigned *error_line){
    return hp39_mpy_run_columns(src,len,heap,bytes,ctx,out,poll,read_line,show_data,error_line,NULL,NULL);
}

#if defined(HP39_VM_NAMES) && defined(HP39_VM_QSTR_HINT)
/* Existing, live mutable locals/globals only. No cold lookup or insertion
 * here: a changed map, stale hint, masked builtin or delete always resolves
 * through the normal runtime. The sole retained state is the old slot byte. */
static inline mp_map_elem_t *hp39_live_slot(mp_obj_dict_t *dict, qstr qst) {
    mp_map_t *map = &dict->map;
    const size_t pos = runner.map_slot[qst % sizeof(runner.map_slot)];
    if (map->all_keys_are_qstrs && !map->is_ordered && !map->is_fixed &&
        pos < map->alloc && map->table[pos].key == MP_OBJ_NEW_QSTR(qst)) {
        return map->table + pos;
    }
    return NULL;
}
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"), optimize("O2")))
#endif
mp_obj_t hp39_name_hit(qstr qst, bool global) {
    const mp_map_elem_t *e = hp39_live_slot(global ? mp_globals_get() : mp_locals_get(), qst);
    if (e) {
        return e->value;
    }
    return global ? mp_load_global(qst) : mp_load_name(qst);
}
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"), optimize("O2")))
#endif
void hp39_name_put(qstr qst, mp_obj_t value, bool global) {
    mp_map_elem_t *e = hp39_live_slot(global ? mp_globals_get() : mp_locals_get(), qst);
    if (e) {
        e->value = value;
    } else if (global) {
        mp_store_global(qst, value);
    } else {
        mp_store_name(qst, value);
    }
}
#endif
