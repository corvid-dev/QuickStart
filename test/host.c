#include <windows.h>
#include <stdint.h>
#include <stdio.h>
static void (*run)(void);

typedef struct {
    uint64_t *args, *ret;
    int count, pad;
} Call;

typedef void (*Fn)(Call *);
static Fn create, scenes;
static unsigned char *b;
static int frame, writes, bad, readyCalls;
static void (*update)(void *);
static char (*ready)(unsigned char *, int);

static void origUpdate(void *s) {}

static char origReady(unsigned char *d, int w) {
    readyCalls++;
    return *(int *)(d + 0x18) == *(int *)(d + w * 0x50) && *(int *)(d + 0x18);
}

static void check(const char *n, int c) {
    printf("%s %s\n", c ? "ok  " : "FAIL", n);
    fflush(stdout);
    if (!c) {
        ExitProcess(60);
    }
}

void scriptRegister(HMODULE h, void (*f)(void)) {
    run = f;
}

void scriptUnregister(HMODULE h) {}

void logLine(const char *msg) {
    puts(msg);
    fflush(stdout);
}

unsigned getGameVersion(void) {
    return bad ? 1 : 1794606036;
}

void *getGameImage(size_t *n) {
    *n = 0xb06d000;
    return b;
}

BOOL memRead(void *p, void *o, size_t n) {
    memcpy(o, p, n);
    return 1;
}

BOOL memWrite(void *p, void *v, size_t n) {
    if (p == b + 0xA943768 || p == b + 0xA943770) {
        if (n != 4 || frame < 411 || frame > 429) {
            ExitProcess(34);
        }
        memcpy(p, v, n);
        return 1;
    }
    printf("frame %d offset %lld size %llu value %f\n", frame, (long long)((char *)p - (char *)b), n,
           *(float *)v);
    fflush(stdout);
    if ((frame != 2 && frame != 409) || p != b + 0x4480 || n != 4 || *(float *)v != .001f) {
        ExitProcess(33);
    }
    writes++;
    memcpy(p, v, n);
    return 1;
}

void orig(Call *c) {}

int hookInstall(HMODULE h, void *t, Fn f, Fn *old, void *sig, int len) {
    if (bad) {
        ExitProcess(77);
    }
    if (memcmp(t, sig, len)) {
        return 0;
    }
    if (t == b + 0x03C19150) {
        scenes = f;
    } else if (t == b + 0x04BF3120) {
        create = f;
    } else if (t == b + 0x27ED280) {
        update = (void *)f;
        *old = (Fn)origUpdate;
        return 3;
    } else if (t == b + 0x41E8C0) {
        ready = (void *)f;
        *old = (Fn)origReady;
        return 4;
    } else {
        ExitProcess(45);
    }
    *old = orig;
    return 1;
}

BOOL hookRemove(int id) {
    return 1;
}

#define AT(T, r) (*(T *)(b + (r)))
static int clears, push, speed;
static uint64_t id, cells[16], args[8];
static int n;

BOOL nativeExists(uint64_t h) {
    return TRUE;
}

void nativeInit(uint64_t h) {
    id = h;
    n = 0;
}

void nativePush64(uint64_t x) {
    args[n++] = x;
}

uint64_t *nativeCall(void) {
    cells[0] = cells[1] = 0;
    switch (id) {
        case 0x6471F11FF69D8A77ull:
            cells[0] = 42;
            break;
        case 0xD1F0E9882BD42914ull:
        case 0x0430B50DC8065BD9ull:
        case 0xB7CB1BED799F158Eull:
        case 0x805BFB3500369134ull:
        case 0x4C80A64DFE011982ull:
            cells[0] = 1;
            break;
        case 0x272487E09EC3EA2Aull:
            cells[0] = frame == 405 || frame == 812;
            break;
        case 0xACD84A9C13C36472ull:
            if (push) {
                *(float *)cells = 1.f;
            }
            break;
        case 0x5ACC207E04945AEFull:
            *(float *)cells = (float)speed;
            break;
        case 0x834CDF67555CB075ull:
            if (n != 4 || args[0] != 42 || args[1] || args[2] || args[3] ||
                (frame != 405 && frame != 441 && frame < 812)) {
                ExitProcess(81);
            }
            clears++;
            break;
    }
    return cells;
}

void scriptWait(DWORD ms) {
    if (bad) {
        ExitProcess(ms == 1000 ? 0 : 55);
    }
    if (!create || !scenes || writes != ((frame >= 2) + (frame >= 409))) {
        ExitProcess(50 + frame);
    }
    if (frame == 0) {
        uint64_t a = 101;
        Call c = {&a, 0, 1, 0};
        scenes(&c);
        create(&c);
    }
    if (frame == 1) {
        AT(unsigned, 0x405c) = 101;
    }
    if (frame == 3) {
        AT(unsigned, 0x7453ed0) = 0;
        AT(float, 0x4480) = 8;
    }
    if (frame == 440) {
        push = 1;
    }
    if (frame == 441) {
        check("a press works before the character is on screen", clears == 2);
        push = 0;
        Sleep(850);
    }
    if (frame == 405) {
        check("first load cleared once", clears == 1 && ms == 0);
    }
    if (frame == 406) {
        AT(unsigned, 0x7453ed0) = 1;
        AT(unsigned, 0x405c) = 102;
    }
    if (frame == 407) {
        uint64_t a = 101;
        Call c = {&a, 0, 1, 0};
        scenes(&c);
        create(&c);
    }
    if (frame == 408) {
        AT(unsigned, 0x405c) = 101;
    }
    if (frame == 410) {
        AT(unsigned, 0xA943768) = 5000;
        AT(unsigned, 0xA94376C) = 77;
        AT(unsigned, 0xA943770) = 4984;
        b[0x9DD7D4D] = 1;
    }
    if (frame == 412) {
        check("surroundings still loading: clock left alone", AT(unsigned, 0xA943768) == 5000);
    }
    if (frame == 412) {
        b[0x9DD7D4D] = 0;
    }
    if (frame == 418) {
        check("first wait skipped, frame count kept", AT(unsigned, 0xA943768) == 7100 &&
                                                          AT(unsigned, 0xA943770) == 7084 &&
                                                          AT(unsigned, 0xA94376C) == 77);
    }
    if (frame == 418) {
        b[0x9DD7D4D] = 1;
    }
    if (frame == 420) {
        b[0x9DD7D4D] = 0;
    }
    if (frame == 426) {
        check("second wait skipped", AT(unsigned, 0xA943768) == 9200);
        b[0x9DD7D4D] = 1;
    }
    if (frame == 427) {
        b[0x9DD7D4D] = 0;
    }
    if (frame == 433) {
        check("never more than two", AT(unsigned, 0xA943768) == 9200);
        AT(unsigned, 0x7453ed0) = 0;
    }
    if (frame == 812) {
        check("save load cleared once", clears == 3);
    }
    if (frame == 814) {
        check("no press: left alone", clears == 3);
        push = 1;
    }
    if (frame == 815) {
        check("press to move: cancelled at once", clears == 4);
    }
    if (frame == 817) {
        check("not again while setting off", clears == 4);
        Sleep(850);
    }
    if (frame == 818) {
        check("still stuck: tried again", clears == 5);
        speed = 2;
    }
    if (frame == 820) {
        Sleep(350);
    }
    if (frame == 822) {
        check("moving: done, back to resting", ms == 100);
        speed = 0;
        Sleep(850);
    }
    if (frame == 824) {
        check("standing still later on: never touched again", clears == 5);
        ExitProcess(0);
    }
    ++frame;
}

void invokeTest(void) {
    bad = GetEnvironmentVariableW(L"FV_TEST_BAD", NULL, 0) > 0;
    b = VirtualAlloc(NULL, 0xb06d000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!b || !run) {
        ExitProcess(25);
    }
    unsigned char bytes[] = {0x83, 0x3d, 0xf9, 0xdb, 0x4c, 0x02, 0, 0x0f, 0x95, 0xc0, 0xc3};
    memcpy(b + 0x4f862d0, bytes, sizeof bytes);
    AT(unsigned, 0x7453ed0) = 1;
    AT(unsigned, 0x8002edc) = 32;
    AT(void *, 0xa9ecac8) = b + 0x1000;
    AT(unsigned, 0x1008) = 1;
    AT(void *, 0x1010) = b + 0x2000;
    AT(unsigned, 0x2010) = 32;
    AT(void *, 0x2018) = b + 0x4000;
    AT(unsigned, 0x405c) = 102;
    AT(float, 0x4480) = 8;
    {
        static unsigned char sc[256], dev[0x200];
        int which = 0;
        unsigned *sig = (unsigned *)(sc + 0x18);
        unsigned char p[] = {0x48, 0x83, 0xec, 0x28, 0xe8, 8,    0, 0, 0, 0x48, 0x83, 0xc4,
                             0x28, 0xc3, 0,    0,    0,    0xb8, 0, 0, 0, 0,    0xc3};
        memcpy(b + 0x27ED730, p, sizeof p);
        unsigned char u[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x28, 0x80, 0xb9, 0x80, 0, 0, 0, 1};
        memcpy(b + 0x27ED280, u, sizeof u);
        unsigned char q[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89, 0xce};
        memcpy(b + 0x41E8C0, q, sizeof q);
        unsigned char s1[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x83, 0x79,
                              0x10, 0,    0x48, 0x89, 0xce, 0x78, 0x34, 0x48};
        memcpy(b + 0x3C19150, s1, 16);
        unsigned char s2[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x40, 0x83,
                              0x79, 0x10, 0,    0x48, 0x89, 0xce, 0x78, 0x57};
        memcpy(b + 0x4BF3120, s2, 16);
        if (!bad) {
            HMODULE m = GetModuleHandleW(L"QuickStart.asi");
            ((void (*)(void))GetProcAddress(m, "ViceHookOnLoad"))();
            check("account hooks installed at load", update && ready);
            *(int **)(dev + 0x190) = &which;
            *(int *)(dev + 0x50) = 777;
            check("idle wait answered at once", ready(dev, 1) == 1);
            update(sc);
            check("hidden screen untouched", !*sig);
            sc[0x48] = 1;
            update(sc);
            check("waits for sign-in", !*sig);
            b[0x27ED730 + 18] = 5;
            sc[0x80] = 1;
            update(sc);
            check("open account list left alone", !*sig);
            sc[0x80] = 0;
            *sig = 9;
            update(sc);
            check("busy screen left alone", *sig == 9);
            *sig = 0;
            update(sc);
            check("account screen passed", *sig == 0x3CCAF19B);
            *sig = 0;
            update(sc);
            check("only once per start", !*sig);
            *(int *)(dev + 0x18) = 0;
            check("device check is real afterwards", !ready(dev, 1));
        }
    }
    run();
}
