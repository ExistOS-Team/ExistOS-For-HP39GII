#include <new>
#include <string>
#include <cstring>
#include "Libs/src/khicas/config.h"
#include "giac.h"
static_assert(sizeof(mpz_t) == sizeof(mp_int), "Giac integer ABI");
extern giac::context *contextptr;
extern "C" void giac_ensure_slab_init(void);
namespace sheet {
void interruptCAS() {
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = true;
}
// Input is a validated query constructed by SheetBridge::buildCasQuery().
bool evaluateCAS(const char *query, char (&out)[96]) {
    giac_ensure_slab_init();
    auto ctx = new (std::nothrow) giac::context();
    if (!ctx)
        return false;
    auto previous = contextptr;
    contextptr = ctx;
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
    bool ok = false;
    {
        giac::python_compat(0, ctx);
        giac::gen source(query, ctx);
        giac::gen result = giac::eval(source, 1, ctx);
        if (!giac::is_undef(result) && !giac::interrupted && !giac::ctrl_c) {
            std::string text = result.print(ctx);
            if (!text.empty() && text.size() < sizeof(out)) {
                strcpy(out, text.c_str());
                ok = true;
            }
        }
    }
    contextptr = previous;
    delete ctx;
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
    return ok;
}
bool derivative(const char *query, char (&out)[96]) {
    return evaluateCAS(query, out);
}
} // namespace sheet
