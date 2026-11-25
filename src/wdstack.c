/* Az őrszem segédje: a főszál hívási lánca fagyáskor (Windows x64; máshol üres).
 * A főszál a wd_stack_init()-et hívja; a figyelő szál a wd_stack_dump()-pal megállítja a főszálat,
 * a .pdata (SEH) adatai alapján visszagörgeti a vermét, és minden címhez kiírja a modult és a modulon
 * belüli eltolást (a saját exe címeit az `addr2line -f -i -e fxfighter.exe` fordítja függvénynévre). */
#include <stdio.h>
#include "wdstack.h"

#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#include <windows.h>
#include <string.h>

static HANDLE g_main_thread;

void wd_stack_init(void)
{
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread,
                    THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
}

static void put_addr(FILE *f, int n, DWORD64 pc)
{
    HMODULE mod = NULL;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(ULONG_PTR)pc, &mod) && mod) {
        GetModuleFileNameA(mod, name, sizeof name);
        const char *b = name;
        for (const char *p = name; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
        /* a saját exe címe a 0x140000000-s alapcímre számolva (az addr2line ezt várja) */
        DWORD64 base = (DWORD64)(ULONG_PTR)mod;
        if (mod == GetModuleHandleA(NULL)) fprintf(f, "    #%-2d %s+0x%llx (addr2line: 0x%llx)\n", n, b,
                                                   (unsigned long long)(pc - base), (unsigned long long)(pc - base + 0x140000000ull));
        else fprintf(f, "    #%-2d %s+0x%llx\n", n, b, (unsigned long long)(pc - base));
        return;
    }
    fprintf(f, "    #%-2d 0x%llx\n", n, (unsigned long long)pc);
}

void wd_stack_dump(FILE *f)
{
    if (!g_main_thread) return;
    if (SuspendThread(g_main_thread) == (DWORD)-1) { fprintf(f, "  (a főszál nem állítható meg)\n"); return; }
    CONTEXT ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.ContextFlags = CONTEXT_FULL;
    if (GetThreadContext(g_main_thread, &ctx)) {
        fprintf(f, "  a főszál hívási lánca:\n");
        for (int n = 0; n < 32 && ctx.Rip; n++) {
            put_addr(f, n, ctx.Rip);
            DWORD64 img = 0;
            PRUNTIME_FUNCTION fe = RtlLookupFunctionEntry(ctx.Rip, &img, NULL);
            if (!fe) {                         /* levél függvény: a visszatérési cím a verem tetején */
                ctx.Rip = *(DWORD64 *)(ULONG_PTR)ctx.Rsp;
                ctx.Rsp += 8;
                continue;
            }
            PVOID hd = NULL; DWORD64 est = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, ctx.Rip, fe, &ctx, &hd, &est, NULL);
        }
    }
    ResumeThread(g_main_thread);
}

#else
void wd_stack_init(void) {}
void wd_stack_dump(FILE *f) { (void)f; }
#endif
