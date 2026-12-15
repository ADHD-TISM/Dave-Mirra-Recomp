"""Checks the memory card backup helpers in runtime/bios.c (file_state, mc_rotate, mc_finish_pending, mc_keep) with
real files, a backup held open by another handle standing in for a program that has it open. Windows only (the hold
is a CreateFileA handle with no sharing). From the repository root:

    python tools/cardtest.py <a C compiler for Windows, such as clang, gcc or x86_64-w64-mingw32-clang>

The helpers are cut out of bios.c (from "move a file; replace = 0" up to mc_backed_up) into a test program in a new
temporary folder, which is built, run there and deleted. Prints one line per check and "ALL PASS"; exit code 0 when
every check passes."""
import os, shutil, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEAD = """#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <windows.h>
typedef unsigned char u8;
#define MC_SIZE (128 * 1024)
"""
TEST = r'''
static u8 img[4][MC_SIZE];
static void mk(int i) { memset(img[i], 0, MC_SIZE); img[i][0] = 'M'; img[i][1] = 'C'; img[i][2] = (u8)i; }
static int is(const char *p, int i) {   /* the file holds card i */
    static u8 buf[MC_SIZE]; FILE *f = fopen(p, "rb"); if (!f) return 0;
    size_t n = fread(buf, 1, MC_SIZE, f); fclose(f); return n == MC_SIZE && !memcmp(buf, img[i], MC_SIZE);
}
static void put(const char *p, int i) {   /* a test file that cannot be made stops the test: its checks would mislead */
    FILE *f = fopen(p, "wb");
    if (!f || fwrite(img[i], 1, MC_SIZE, f) != MC_SIZE || fclose(f)) { printf("FAIL could not write %s\n", p); exit(2); }
}
static HANDLE hold(const char *p) { return CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); }
static int fails;
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }
static void clean(void) { const char *n[] = { "c.mcd", "c.mcd.bak1", "c.mcd.bak2", "c.mcd.bak3", "c.mcd.bak1.new", "c.mcd.bak1.new.tmp" };
    for (int i = 0; i < 6; i++) remove(n[i]); }
int main(void) {
    for (int i = 0; i < 4; i++) mk(i);
    /* 1. normal: bak1=1, bak2=2, keep 0 -> bak1=0, bak2=1, bak3=2 */
    clean(); put("c.mcd.bak1", 1); put("c.mcd.bak2", 2);
    int r = mc_keep("c.mcd", img[0]);
    check("normal rotation: 2, and every card moved down", r == 2 && is("c.mcd.bak1", 0) && is("c.mcd.bak2", 1) && is("c.mcd.bak3", 2));
    /* 2. bak2 held: the rotation stops at once, the card waits in .bak1.new, nothing is lost */
    clean(); put("c.mcd.bak1", 1); put("c.mcd.bak2", 2);
    HANDLE h = hold("c.mcd.bak2");
    r = mc_keep("c.mcd", img[0]);
    check("a held backup: 1 (waiting), the card in .bak1.new, the others untouched", r == 1 && is("c.mcd.bak1.new", 0) && is("c.mcd.bak1", 1));
    /* 3. still held: a second keep of another card must not take the waiting card's place */
    r = mc_keep("c.mcd", img[3]);
    check("still held: 0, and the waiting card is not written over", r == 0 && is("c.mcd.bak1.new", 0));
    CloseHandle(h);
    check("the held backup is untouched", is("c.mcd.bak2", 2) && file_state("c.mcd.bak3") == 0);
    /* 4. let go: the waiting card is put in place first, then the new one */
    r = mc_keep("c.mcd", img[3]);
    check("let go: the waiting card goes in place before the new one", r == 2 && is("c.mcd.bak1", 3) && is("c.mcd.bak2", 0) && is("c.mcd.bak3", 1));
    check("no .bak1.new left", file_state("c.mcd.bak1.new") == 0);
    /* 5. file_state on a missing file */
    check("file_state: missing is 0", file_state("nope.mcd") == 0);
    /* 6. a waiting backup with .bak1 already empty (only the last move failed before): no second rotation */
    clean(); put("c.mcd.bak2", 1); put("c.mcd.bak3", 2); put("c.mcd.bak1.new", 0);
    r = mc_finish_pending("c.mcd");
    check("finishing with .bak1 empty keeps every backup", r == 1 && is("c.mcd.bak1", 0) && is("c.mcd.bak2", 1) && is("c.mcd.bak3", 2));
    /* 7. bak1 held: bak2 -> bak3 is done, bak1 -> bak2 fails; then let go and finish: every card is still there */
    clean(); put("c.mcd.bak1", 1); put("c.mcd.bak2", 2); put("c.mcd.bak3", 3);
    h = hold("c.mcd.bak1");
    r = mc_keep("c.mcd", img[0]);
    check("half a rotation: 1, .bak2 moved to .bak3, .bak1 and the waiting card kept",
          r == 1 && is("c.mcd.bak3", 2) && file_state("c.mcd.bak2") == 0 && is("c.mcd.bak1.new", 0));
    CloseHandle(h);
    check("half a rotation: .bak1 untouched", is("c.mcd.bak1", 1));
    r = mc_finish_pending("c.mcd");
    check("half a rotation, finished: bak1=0, bak2=1, bak3=2", r == 1 && is("c.mcd.bak1", 0) && is("c.mcd.bak2", 1) && is("c.mcd.bak3", 2));
    clean();
    printf("%s\n", fails ? "SOME FAILED" : "ALL PASS");
    return fails != 0;
}
'''


def main(argv):
    if len(argv) != 2 or os.name != 'nt':
        print(__doc__); return 2
    src = open(os.path.join(ROOT, 'runtime', 'bios.c'), encoding='utf-8').read()
    a = src.index('/* move a file; replace = 0 fails')
    b = src.index('static int mc_backed_up[2];')
    helpers = src[a:b].replace('__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);', '')
    helpers = '#define log_path(p) (p)   /* runtime/logpriv.c: the log\'s user-folder replacement, not needed here */\n' + helpers
    work = tempfile.mkdtemp(prefix='cardtest-')
    try:
        c = os.path.join(work, 'cardtest.c')
        with open(c, 'w', encoding='utf-8') as f: f.write(HEAD + helpers + TEST)
        exe = os.path.join(work, 'cardtest.exe')
        if subprocess.run([argv[1], '-O1', c, '-o', exe]).returncode != 0:
            print('the test did not build'); return 2
        return subprocess.run([exe], cwd=work).returncode
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main(sys.argv))
