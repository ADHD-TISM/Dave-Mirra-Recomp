/* Crash reports. When the game crashes, crash-YYYYMMDD-HHMMSS/ is made in the working directory (the game folder, where
   dmrecomp.ini and last-run.log are) with:
     crash.txt     what failed and where: the error, the host address (with what addr2line needs), the guest's state
     dmrecomp.dmp  a minidump (Windows only), for a debugger
     dmrecomp.ini  the settings the game ran with
     last-run.log  the log up to the crash, when the launcher keeps one there
   On Windows a dialog then says where the folder is and offers to open it, and the game ends with exit code 1. Elsewhere
   the report is written and the signal's default action follows (a core file where the system makes one); no dialog.
   No dialog either when DMRECOMP_GFX_TEST is set (scripted test runs). Under a debugger nothing here runs.
   --crash-at FRAME[:null|stack|abort] makes the game crash on purpose at that frame, to test this.
   At each start only the newest CRASH_KEEP report folders are kept; older ones are deleted (only the files a report
   holds: a folder with anything else in it stays).
   crash_open_folder() opens the game folder (the logs and the reports) in the system's file browser: the in-game menu's
   "Open log folder". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include "game.h"   /* GAME_NAME, GAME_SERIAL */

void host_crash_report(FILE *o);   /* host_common.c: the guest's state */

unsigned g_crash_test_frame;       /* --crash-at: 0 = never */
static int crash_test_kind;        /* 0 null write, 1 stack overflow, 2 abort() */
static int crash_quiet;            /* DMRECOMP_GFX_TEST is set: no dialog */
static char crash_dir[64];         /* the report folder (crash-<time>[-N]), relative to the working directory */

void crash_set_test(const char *arg) {
    char *e; g_crash_test_frame = (unsigned)strtoul(arg, &e, 10);
    crash_test_kind = !strcmp(e, ":stack") ? 1 : !strcmp(e, ":abort") ? 2 : 0;
}
static volatile int crash_sink;
static int crash_recurse(int n) {   /* deeper until the stack runs out (crash_sink is never that large) */
    volatile char pad[4096]; pad[0] = (char)n;
    return n == crash_sink - 1 ? 0 : crash_recurse(n + 1) + pad[0];
}
void crash_test(void) {
    fprintf(stderr, "[crash] --crash-at: crashing on purpose (%s)\n", crash_test_kind == 1 ? "stack" : crash_test_kind == 2 ? "abort" : "null");
    if (crash_test_kind == 1) crash_sink = crash_recurse(0);
    else if (crash_test_kind == 2) abort();
    else *(volatile int *)(size_t)crash_sink = 1;   /* crash_sink is 0: a write to address 0 */
}

/* crash-<local time>; a second crash in the same second gets -2, -3 ... 1 when a new folder was made (crash_dir) */
static int crash_name(int (*make)(const char *)) {
    time_t t = time(NULL); struct tm *tm = localtime(&t);
    char base[40];
    if (tm) strftime(base, sizeof base, "crash-%Y%m%d-%H%M%S", tm); else snprintf(base, sizeof base, "crash-%ld", (long)t);
    snprintf(crash_dir, sizeof crash_dir, "%s", base);
    if (make(crash_dir)) return 1;
    for (int i = 2; i < 100; i++) {
        snprintf(crash_dir, sizeof crash_dir, "%s-%d", base, i);
        if (make(crash_dir)) return 1;
    }
    crash_dir[0] = 0;   /* no folder: nothing is written in one, and no dialog says one was saved */
    return 0;
}
static void crash_copy(const char *from, const char *name) {
    char to[600]; snprintf(to, sizeof to, "%s/%s", crash_dir, name);
    FILE *in = fopen(from, "rb"); if (!in) return;
    FILE *out = fopen(to, "wb");
    if (out) { char buf[8192]; size_t n; while ((n = fread(buf, 1, sizeof buf, in)) > 0) fwrite(buf, 1, n, out); fclose(out); }
    fclose(in);
}
/* ---- old reports ---- */
#define CRASH_KEEP 5
static const char *const crash_files[] = { "crash.txt", "dmrecomp.dmp", "dmrecomp.ini", "last-run.log" };   /* what a report holds */
/* a name crash_name gives: crash-YYYYMMDD-HHMMSS, or that with -N */
static int crash_is_report(const char *n) {
    if (strncmp(n, "crash-", 6)) return 0;
    const char *p = n + 6;
    for (int i = 0; i < 15; i++) if (i == 8 ? p[i] != '-' : (p[i] < '0' || p[i] > '9')) return 0;
    p += 15;
    if (!*p) return 1;
    if (*p++ != '-' || !*p) return 0;
    for (; *p; p++) if (*p < '0' || *p > '9') return 0;
    return 1;
}
static int crash_name_cmp(const void *a, const void *b) {   /* oldest first: the names hold the time; -10 after -9 */
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    int c = strncmp(x, y, 21); if (c) return c;
    long nx = x[21] ? strtol(x + 22, NULL, 10) : 1, ny = y[21] ? strtol(y + 22, NULL, 10) : 1;
    return nx < ny ? -1 : nx > ny;
}
static int crash_rmdir(const char *p);
static int crash_only_report(const char *dir);   /* 1 when the folder holds nothing but crash_files */
static int crash_known(const char *f) {
    for (unsigned k = 0; k < sizeof crash_files / sizeof *crash_files; k++) if (!strcmp(f, crash_files[k])) return 1;
    return 0;
}
static void crash_prune(char **names, int n) {
    if (n <= CRASH_KEEP) return;
    qsort(names, (size_t)n, sizeof *names, crash_name_cmp);
    for (int i = 0; i < n - CRASH_KEEP; i++) {
        if (!crash_only_report(names[i])) continue;   /* someone put something of their own in it */
        char f[600];
        for (unsigned k = 0; k < sizeof crash_files / sizeof *crash_files; k++) {
            snprintf(f, sizeof f, "%s/%s", names[i], crash_files[k]); remove(f);
        }
        if (crash_rmdir(names[i])) fprintf(stderr, "[crash] removed the old report %s (the newest %d are kept)\n", names[i], CRASH_KEEP);
    }
}

static void crash_head(FILE *o, const char *what) {
    time_t t = time(NULL);
    fprintf(o, "dmrecomp crash report\ngame: %s (%s)\nbuilt: %s %s\nwhen: %s", GAME_NAME, GAME_SERIAL, __DATE__, __TIME__, ctime(&t));
    fprintf(o, "error: %s\n", what);
}

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <shellapi.h>

static EXCEPTION_POINTERS *crash_ep;
static DWORD crash_tid;
static volatile LONG crash_once;

static int make_dir(const char *p) { return CreateDirectoryA(p, NULL) != 0; }
static int crash_rmdir(const char *p) { return RemoveDirectoryA(p) != 0; }   /* only when empty */
static int crash_only_report(const char *dir) {
    char pat[600]; snprintf(pat, sizeof pat, "%s\\*", dir);
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = 1;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !crash_known(fd.cFileName)) { ok = 0; break; }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return ok;
}
static void crash_clean(void) {
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA("crash-*", &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    static char store[64][64]; char *names[64]; int n = 0;
    do {
        /* a junction or link named like a report is never followed: its target is not ours to empty */
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            && crash_is_report(fd.cFileName) && strlen(fd.cFileName) < 64 && n < 64) {
            snprintf(store[n], sizeof store[n], "%s", fd.cFileName); names[n] = store[n]; n++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    crash_prune(names, n);
}
int crash_open_folder(void) {
    char full[MAX_PATH];
    if (!GetCurrentDirectoryA(sizeof full, full)) return 0;
    return (INT_PTR)ShellExecuteA(NULL, "open", full, NULL, NULL, SW_SHOWNORMAL) > 32;
}

static const char *exc_name(DWORD c) {
    switch (c) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow (the game's calls went too deep)";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "page could not be read in";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "misaligned data";
    case 0xE00000ABu: return "abort()";
    default: return "exception";
    }
}

static void write_dump(void) {
    typedef BOOL (WINAPI *MDWD)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    HMODULE h = LoadLibraryExA("dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);   /* the system's copy, never one beside the game */
    MDWD dump = h ? (MDWD)(void *)GetProcAddress(h, "MiniDumpWriteDump") : NULL;
    if (!dump) return;
    char path[600]; snprintf(path, sizeof path, "%s\\dmrecomp.dmp", crash_dir);
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION mei = { crash_tid, crash_ep, FALSE };
    /* small: thread stacks, registers and the module list, without the modules' data (the guest's memory and the
       pictures were most of the 15 to 30 MB); the report stays on this PC, nothing is sent anywhere */
    dump(GetCurrentProcess(), GetCurrentProcessId(), f,
         (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules), &mei, NULL, NULL);
    CloseHandle(f);
}

/* the module an address is in, its offset there and, for addr2line, the address in the module's own (preferred) layout */
static void where(FILE *o, const char *label, const void *addr) {
    HMODULE m = NULL; char name[MAX_PATH] = "?";
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &m) || !m) {
        fprintf(o, "%s: %p (in no module)\n", label, addr); return;
    }
    GetModuleFileNameA(m, name, sizeof name);
    const char *base = strrchr(name, '\\'); base = base ? base + 1 : name;
    size_t rva = (size_t)((const char *)addr - (const char *)m);
    /* the base the file itself names: the loaded header holds where the module was put instead */
    unsigned long long pref = 0; unsigned char h[4096];
    FILE *f = fopen(name, "rb");
    if (f) {
        size_t n = fread(h, 1, sizeof h, f); fclose(f);
        unsigned long e = n >= 0x40 ? (unsigned long)(h[0x3c] | h[0x3d] << 8 | h[0x3e] << 16 | (unsigned long)h[0x3f] << 24) : 0;
        if (e && e + 24 + 32 <= n && !memcmp(h + e, "PE\0\0", 4)) {
            const unsigned char *opt = h + e + 24;
            if (opt[0] == 0x0b && opt[1] == 0x02) for (int i = 7; i >= 0; i--) pref = pref << 8 | opt[24 + i];   /* PE32+ */
            else if (opt[0] == 0x0b && opt[1] == 0x01) for (int i = 3; i >= 0; i--) pref = pref << 8 | opt[28 + i];   /* PE32 */
        }
    }
    if (pref) fprintf(o, "%s: %p = %s+0x%zx (addr2line -f -e %s 0x%llx)\n", label, addr, base, rva, base, pref + rva);
    else fprintf(o, "%s: %p = %s+0x%zx\n", label, addr, base, rva);
}

static BOOL CALLBACK hide_own(HWND w, LPARAM pid) {
    DWORD p = 0; GetWindowThreadProcessId(w, &p);
    /* Async: ShowWindow would wait for the window's own thread, and that may be the one that crashed (waiting on us) */
    if (p == (DWORD)pid && IsWindowVisible(w)) ShowWindowAsync(w, SW_HIDE);
    return TRUE;
}

/* The worker's stages, for crash_filter's waits: the files can hang only on a broken disk, the dialog waits for the
   player, and the log line last may wait for ever on a stdio lock the crashed thread holds. */
static HANDLE crash_files_done, crash_dialog_done;
static DWORD WINAPI crash_worker(LPVOID unused) {
    (void)unused;
    const EXCEPTION_RECORD *er = crash_ep->ExceptionRecord;
    char what[256];
    snprintf(what, sizeof what, "%s (code %08lx)", exc_name(er->ExceptionCode), (unsigned long)er->ExceptionCode);
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2) {
        size_t n = strlen(what);
        snprintf(what + n, sizeof what - n, ", %s address %p", er->ExceptionInformation[0] == 1 ? "writing" : er->ExceptionInformation[0] == 8 ? "running" : "reading",
                 (void *)er->ExceptionInformation[1]);
    }
    int have_dir = crash_name(make_dir), saved = 0;
    if (have_dir) {   /* the report folder first: it is what is kept; no stdio stream the crashed thread may hold */
        write_dump();
        char path[600]; snprintf(path, sizeof path, "%s\\crash.txt", crash_dir);
        FILE *o = fopen(path, "w");
        if (o) {
            crash_head(o, what);
            where(o, "host address", er->ExceptionAddress);
#ifdef _WIN64
            fprintf(o, "host rsp: %p, thread %lu\n", (void *)crash_ep->ContextRecord->Rsp, (unsigned long)crash_tid);
#endif
            host_crash_report(o);
            saved = !ferror(o);
            if (fclose(o)) saved = 0;
        }
        crash_copy("dmrecomp.ini", "dmrecomp.ini");
        crash_copy("last-run.log", "last-run.log");
    }
    SetEvent(crash_files_done);
    if (!crash_quiet) {
        char full[MAX_PATH] = "";
        if (saved && !GetFullPathNameA(crash_dir, sizeof full, full, NULL)) snprintf(full, sizeof full, "%s", crash_dir);
        EnumWindows(hide_own, (LPARAM)GetCurrentProcessId());   /* a fullscreen game window must not cover the box */
        char msg[1024];
        if (saved) {
            snprintf(msg, sizeof msg, GAME_NAME " stopped because of an error:\n%s\n\nA report was saved in:\n%s\n\n"
                     "Please send that folder along with a bug report.\n\nOpen the folder now?", what, full);
            int yes = MessageBoxA(NULL, msg, "dmrecomp", MB_ICONERROR | MB_YESNO | MB_TOPMOST | MB_SETFOREGROUND) == IDYES;
            SetEvent(crash_dialog_done);   /* answered: opening the folder below comes under crash_filter's bounded wait */
            if (yes) ShellExecuteA(NULL, "open", full, NULL, NULL, SW_SHOWNORMAL);
        } else {
            snprintf(msg, sizeof msg, GAME_NAME " stopped because of an error:\n%s\n\nNo report could be saved "
                     "(it could not be written in the game's folder).", what);
            MessageBoxA(NULL, msg, "dmrecomp", MB_ICONERROR | MB_OK | MB_TOPMOST | MB_SETFOREGROUND);
        }
    }
    SetEvent(crash_dialog_done);
    /* the same into the log, last: this may wait for ever on a lock the crashed thread holds (crash_filter does not) */
    fprintf(stderr, "[crash] ");
    crash_head(stderr, what);
    where(stderr, "host address", er->ExceptionAddress);
    host_crash_report(stderr);
    fprintf(stderr, "[crash] report folder: %s\n", have_dir ? crash_dir : "(none could be made)");
    fflush(stderr);
    return 0;
}

static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep) {
    if (InterlockedExchange(&crash_once, 1)) { Sleep(INFINITE); }   /* a second thread crashing meanwhile waits for the end */
    crash_ep = ep; crash_tid = GetCurrentThreadId();
    crash_files_done = CreateEventA(NULL, TRUE, FALSE, NULL);
    crash_dialog_done = CreateEventA(NULL, TRUE, FALSE, NULL);
    /* the report runs on a fresh thread: the crashed one may have almost no stack left */
    HANDLE t = CreateThread(NULL, 1 << 20, crash_worker, NULL, 0, NULL);
    if (t) {
        /* bounded waits, so a hung write never keeps a crashed game alive; only the dialog waits for the player */
        /* the dialog's unbounded wait only once the files are done: a worker stuck before that never gets to it */
        if (crash_files_done && crash_dialog_done && WaitForSingleObject(crash_files_done, 30000) == WAIT_OBJECT_0) {
            WaitForSingleObject(crash_dialog_done, crash_quiet ? 0 : INFINITE);
            WaitForSingleObject(t, 2000);   /* the log line, if stderr is free */
        }
        CloseHandle(t);
    }
    TerminateProcess(GetCurrentProcess(), 1);
    return EXCEPTION_EXECUTE_HANDLER;
}
static void on_abort(int sig) { (void)sig; RaiseException(0xE00000ABu, EXCEPTION_NONCONTINUABLE, 0, NULL); }

void crash_init(void) {
    crash_quiet = getenv("DMRECOMP_GFX_TEST") != NULL;   /* read once, here */
    crash_clean();
    ULONG guarantee = 64 * 1024; SetThreadStackGuarantee(&guarantee);   /* room for the filter after a stack overflow */
    SetUnhandledExceptionFilter(crash_filter);
    signal(SIGABRT, on_abort);
}

#else   /* POSIX: Linux, Steam Deck */
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <unistd.h>
#if defined(__GLIBC__)
#include <execinfo.h>
#endif

static int make_dir(const char *p) { return mkdir(p, 0755) == 0; }
static int crash_rmdir(const char *p) { return rmdir(p) == 0; }   /* only when empty */
#include <dirent.h>
static int crash_only_report(const char *dir) {
    DIR *d = opendir(dir); if (!d) return 0;
    int ok = 1; struct dirent *e;
    while (ok && (e = readdir(d)))
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..") && !crash_known(e->d_name)) ok = 0;
    closedir(d);
    return ok;
}
static void crash_clean(void) {
    DIR *d = opendir("."); if (!d) return;
    static char store[64][64]; char *names[64]; int n = 0; struct dirent *e; struct stat st;
    while ((e = readdir(d)) && n < 64)
        /* lstat: a symlink named like a report is not a folder of ours, and is never followed */
        if (crash_is_report(e->d_name) && strlen(e->d_name) < 64 && lstat(e->d_name, &st) == 0 && S_ISDIR(st.st_mode)) {
            snprintf(store[n], sizeof store[n], "%s", e->d_name); names[n] = store[n]; n++;
        }
    closedir(d);
    crash_prune(names, n);
}
int crash_open_folder(void) {
    /* two forks: the middle one ends at once and is waited for here, so xdg-open is never left as a zombie of the game */
    pid_t p = fork();
    if (p == 0) {
        pid_t q = fork();
        if (q == 0) { execlp("xdg-open", "xdg-open", ".", (char *)NULL); _exit(127); }
        _exit(q > 0 ? 0 : 1);   /* 1: the opener could not be started */
    }
    if (p < 0) return 0;
    int st, r;
    while ((r = waitpid(p, &st, 0)) < 0 && errno == EINTR) {}
    return r == p && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

static void on_signal(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    /* The report below uses stdio, which is not safe in a signal handler: a crash inside malloc or stdio can make it
       wait for ever on a lock. alarm (safe here) ends the process in 5 s if so, rather than leaving a hung game. */
    alarm(5);
    char what[160];
    snprintf(what, sizeof what, "%s (signal %d), address %p", sig == SIGSEGV ? "segmentation fault" : sig == SIGBUS ? "bus error" :
             sig == SIGILL ? "illegal instruction" : sig == SIGFPE ? "arithmetic error" : sig == SIGABRT ? "abort()" : "signal",
             sig, si ? si->si_addr : NULL);
    int have_dir = crash_name(make_dir);
    char path[600]; snprintf(path, sizeof path, "%s/crash.txt", crash_dir);
    for (int pass = 0; pass < 2; pass++) {
        FILE *o = pass ? stderr : have_dir ? fopen(path, "w") : NULL;
        if (!o) continue;
        if (pass) fprintf(o, "[crash] ");
        crash_head(o, what);
        host_crash_report(o);
#if defined(__GLIBC__)
        { void *bt[32]; int n = backtrace(bt, 32); fprintf(o, "host backtrace:\n"); fflush(o); backtrace_symbols_fd(bt, n, fileno(o)); }
#endif
        if (pass) fprintf(o, "[crash] report folder: %s\n", have_dir ? crash_dir : "(none could be made)"); else fclose(o);
    }
    fflush(stderr);
    if (have_dir) {
        crash_copy("dmrecomp.ini", "dmrecomp.ini");
        crash_copy("last-run.log", "last-run.log");
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

void crash_init(void) {
    crash_quiet = getenv("DMRECOMP_GFX_TEST") != NULL;
    crash_clean();
    static char alt[64 * 1024];   /* the handler's own stack, for a stack overflow; on the game thread, which calls this */
    stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt, .ss_flags = 0 };
    sigaltstack(&ss, NULL);
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal; sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, NULL);
    (void)crash_quiet;
}
#endif
