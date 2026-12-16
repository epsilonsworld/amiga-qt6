#include <QtCore/qset.h>
#include <cstring>
#include "qamigaglcontext.h"
#include <proto/ogles2.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#ifdef EPM_GLBRIDGE
#include "epm_glbridge.h"
#endif

QT_BEGIN_NAMESPACE

int QAmigaOpenGLContext::noContexts = 0;

// EPM: "setenv EPM_GLTRACE 1" (Shell) or "setenv EPM_GLTRACE RAM:gl.txt" (file): what the
// OpenGL side does on a real machine, since none of it can be tried in QEMU.
static FILE *epm_gltrace_file()
{
    static FILE *f = nullptr;
    static bool done = false;
    if (!done) {
        done = true;
        const char *v = getenv("EPM_GLTRACE");
        if (v && *v)
            f = strchr(v, ':') ? fopen(v, "a") : stderr;
        if (v && *v && !f)
            f = stderr;
    }
    return f;
}

void epm_gltrace(const char *fmt, ...)
{
    FILE *f = epm_gltrace_file();
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    fputs("GL: ", f);
    vfprintf(f, fmt, ap);
    fputc('\n', f);
    va_end(ap);
    fflush(f);
}

bool epm_gltrace_on() { return epm_gltrace_file() != nullptr; }
struct Library *OGLES2Library;
struct OGLES2IFace *IOGLES2;

struct Screen *qt_intuition_screen = 0;

QFunctionPointer QAmigaOpenGLContext::getProcAddress(const char *procName)
{
    if (!IOGLES2)
        return nullptr;
    void *real = aglGetProcAddress(procName);
    if (!real && epm_gltrace_on()) {
        // Qt asks for every GLES3/desktop function, each also with ARB/OES/EXT/ANGLE/NV
        // endings, once per context: log each base name once only
        static const char *const suffixes[] = { "ARB", "OES", "EXT", "ANGLE", "NV" };
        QByteArray name(procName);
        bool variant = false;
        for (const char *sfx : suffixes)
            if (name.endsWith(sfx) && name.size() > int(strlen(sfx)) + 2) { variant = true; break; }
        static QSet<QByteArray> logged;
        if (!variant && !logged.contains(name)) {
            logged.insert(name);
            epm_gltrace("getProcAddress(%s): not in ogles2.library", procName);
        }
    }
#ifdef EPM_GLBRIDGE
    // EPM: AmigaOne A1222 (SPE): ogles2.library takes float arguments in FPRs, an SPE
    // program passes them in GPRs. GL functions with float arguments are called through
    // classic hard-float wrappers (epm_glbridge_hf.c); all others need nothing.
    if (real) {
        for (size_t i = 0; i < sizeof(epm_glbridge_table) / sizeof(epm_glbridge_table[0]); i++) {
            if (!strcmp(procName, epm_glbridge_table[i].name)) {
                epm_glbridge_real[i] = real;
                epm_gltrace("getProcAddress(%s): through the SPE float bridge", procName);
                return QFunctionPointer(epm_glbridge_table[i].wrapper);
            }
        }
    }
#endif
    return QFunctionPointer(real);
}

QT_END_NAMESPACE