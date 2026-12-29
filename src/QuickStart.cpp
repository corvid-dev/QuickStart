
#define NOMINMAX
#include "../sdk/natives.h"
#include <atomic>
#include <cstring>

constexpr unsigned supportedBuild = 1794606036u;

namespace {
using U = uintptr_t;

struct Call {
    uint64_t *args, *result;
    int count, spare;
};

using Command = void (*)(Call *);
HMODULE module;
U base;
Command originalScene, originalCreate;
constexpr U scenes = 0x03C19150, createScene = 0x04BF3120;
constexpr U loading = 0x07453ed0, manager = 0x0A9ECAC8, current = 0x08002EDC;
constexpr unsigned char sceneBytes[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x83, 0x79,
                                        0x10, 0,    0x48, 0x89, 0xce, 0x78, 0x34, 0x48};
constexpr unsigned char createBytes[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x40, 0x83,
                                         0x79, 0x10, 0,    0x48, 0x89, 0xce, 0x78, 0x57};
constexpr unsigned char loadingBytes[] = {0x83, 0x3d, 0xf9, 0xdb, 0x4c, 0x02, 0, 0x0f, 0x95, 0xc0, 0xc3};

constexpr U accountUpdate = 0x027ED280, signedIn = 0x027ED730, deviceReady = 0x0041E8C0;
constexpr unsigned char updateBytes[] = {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x28,
                                         0x80, 0xb9, 0x80, 0,    0,    0,    1};
constexpr unsigned char signedInBytes[] = {0x48, 0x83, 0xec, 0x28, 0xe8};
constexpr unsigned char readyBytes[] = {0x41, 0x56, 0x56, 0x57, 0x53, 0x48,
                                        0x83, 0xec, 0x28, 0x48, 0x89, 0xce};
constexpr unsigned goOn = 0x3CCAF19B; // the signal the button gives
using Update = void (*)(void *);
using Player = uint64_t (*)();
using Ready = bool (*)(unsigned char *, int);
Update originalUpdate;
Player player;
Ready originalReady;
std::atomic<bool> passed{false};

template <class T> bool readAt(U addr, T &out) {
    return memRead(reinterpret_cast<void *>(addr), &out, sizeof(out)) != 0;
}

bool isLoading() {
    unsigned value = 0;
    return readAt(base + loading, value) && value != 0;
}

void onUpdate(void *self) {
    originalUpdate(self);
    if (passed || !self) {
        return;
    }
    auto screen = static_cast<unsigned char *>(self);
    unsigned signal = 0;
    std::memcpy(&signal, screen + 0x18, sizeof(signal));
    if (!(screen[0x48] & 1) || signal) {
        return; // not shown yet, or already going on
    }
    static bool toldPicker = false, toldWait = false;
    if (screen[0x80] & 1) { // Respect manual account selection.
        if (!toldPicker) {
            toldPicker = true;
            logLine("QuickStart: account list is open, waiting for a choice");
        }
        return;
    }
    if (!player()) {
        if (!toldWait) {
            toldWait = true;
            logLine("QuickStart: account screen shown, waiting for sign-in");
        }
        return;
    }
    if (passed.exchange(true)) {
        return; // Only advance the initial sign-in screen.
    }
    std::memcpy(screen + 0x18, &goOn, sizeof(goOn));
    logLine("QuickStart: account screen passed");
}

// Skip the initial input wait once the active device is known.
bool onReady(unsigned char *devices, int who) {
    if (originalReady(devices, who)) {
        return true;
    }
    if (passed || !devices || who < 0 || who >= 5) {
        return false; // Preserve normal device handling after startup.
    }
    int *which = nullptr;
    std::memcpy(&which, devices + 0x190, sizeof(which));
    if (!which || *which < 0 || *which >= 5) {
        return false;
    }
    std::memcpy(devices + *which * 0x50 + 0x18, devices + who * 0x50, 4);
    return originalReady(devices, who);
}

void installAccount() {
    unsigned char code[sizeof(signedInBytes)];
    if (!readAt(base + signedIn, code) || std::memcmp(code, signedInBytes, sizeof(code))) {
        logLine("QuickStart: account screen stays - unsupported image");
        return;
    }
    player = reinterpret_cast<Player>(base + signedIn);
    if (hookInstall(module, (void *)(base + accountUpdate), (void *)onUpdate, (void **)&originalUpdate,
                    updateBytes, sizeof(updateBytes)) <= 0) {
        logLine("QuickStart: account screen stays - hook conflict");
        return;
    }
    if (hookInstall(module, (void *)(base + deviceReady), (void *)onReady, (void **)&originalReady,
                    readyBytes, sizeof(readyBytes)) <= 0) {
        logLine("QuickStart: wait before the account screen stays - hook conflict");
    }
    logLine("QuickStart: account screen skip armed");
}

// The lock protects scene candidates shared by callbacks and the script fiber.
SRWLOCK lock = SRWLOCK_INIT;

struct Selection {
    bool active;
    unsigned names[8], count;
};

Selection pending{};

void onScenes(Call *call) {
    if (isLoading()) {
        AcquireSRWLockExclusive(&lock);
        if (!pending.active) {
            pending = {true, {}, 0};
        }
        ReleaseSRWLockExclusive(&lock);
    }
    originalScene(call);
}

void onCreate(Call *call) {
    if (call && call->args && call->count >= 1 && isLoading()) {
        AcquireSRWLockExclusive(&lock);
        if (pending.active && pending.count < 8) {
            pending.names[pending.count++] = static_cast<unsigned>(call->args[0]);
        }
        ReleaseSRWLockExclusive(&lock);
    }
    originalCreate(call);
}

struct Group {
    unsigned char slots[16];

    struct Item {
        unsigned id, pad;
        U address;
    } items[16];
};

static_assert(sizeof(Group) == 0x110);

bool shortenCameraFlight(const Selection &selection) {
    unsigned id = 0, count = 0;
    U table = 0, rows = 0;
    if (!readAt(base + current, id) || !id || !readAt(base + manager, table) || !table ||
        !readAt(table + 8, count) || !count || count > 4096 || !readAt(table + 16, rows) || !rows) {
        return false;
    }
    for (unsigned i = 0; i < count; i++) {
        Group group{};
        if (!readAt(rows + i * sizeof(Group), group)) {
            return false;
        }
        for (int k = 0; k < 16; k++) {
            const auto &item = group.items[k];
            if (group.slots[k] >= 128 || item.id != id) {
                continue;
            }
            U scene = item.address;
            unsigned name = 0, confirm = 0;
            float length = 0;
            if (!scene || !readAt(scene + 0x5c, name) || !name || !readAt(scene + 0x480, length) ||
                !(length > .5f && length < 60.f)) {
                return false;
            }
            for (unsigned n = 0; n < selection.count; n++) {
                if (selection.names[n] != name) {
                    continue;
                }
                Group::Item check{};
                if (!isLoading() || !readAt(base + current, confirm) || confirm != id ||
                    !readAt(rows + i * sizeof(Group) + 16 + k * 16, check) || check.id != id ||
                    check.address != scene) {
                    return false;
                }
                const float duration = .001f;
                return memWrite(reinterpret_cast<void *>(scene + 0x480), &duration, sizeof(duration)) != 0;
            }
            return false;
        }
    }
    return false;
}

bool installHooks() {
    size_t size = 0;
    base = reinterpret_cast<U>(getGameImage(&size));
    unsigned char code[sizeof(loadingBytes)];
    if (!base || getGameVersion() != supportedBuild || size < manager + 8 ||
        !readAt(base + 0x4f862d0, code) || std::memcmp(code, loadingBytes, sizeof(code))) {
        return false;
    }
    int initial = hookInstall(module, (void *)(base + createScene), (void *)onCreate,
                              (void **)&originalCreate, createBytes, sizeof(createBytes));
    if (initial <= 0) {
        return false;
    }
    if (hookInstall(module, (void *)(base + scenes), (void *)onScenes, (void **)&originalScene, sceneBytes,
                    sizeof(sceneBytes)) <= 0) {
        hookRemove(initial);
        return false;
    }
    installAccount(); // Account handling is independent of scene shortening.
    return true;
}

INIT_ONCE once = INIT_ONCE_STATIC_INIT;

BOOL CALLBACK arm(PINIT_ONCE, void *, void **) {
    return installHooks() ? TRUE : FALSE;
}

bool ensureHooks() {
    return InitOnceExecuteOnce(&once, arm, nullptr, nullptr) != 0;
}

// Advance both script timestamps together to preserve the frame delta.

constexpr U surroundings = 0x09DD7D4D, clockNow = 0x0A943768,
            clockBefore = clockNow + 8;

struct LoadingWaits {
    bool busy = false;
    int idle = 0, skipped = 0;

    void tick() {
        unsigned char state = 0;
        if (skipped >= 2 || !readAt(base + surroundings, state)) {
            return;
        }
        if (state & 1) {
            busy = true;
            idle = 0;
            return;
        }
        if (!busy || ++idle < 4) {
            return; // Allow the loading state to settle before advancing the clock.
        }
        busy = false;
        unsigned time = 0, before = 0;
        if (!readAt(base + clockNow, time) || !readAt(base + clockBefore, before) || time - before > 5000) {
            return; // not a clock
        }
        time += 2100;
        before += 2100;
        if (memWrite(reinterpret_cast<void *>(base + clockNow), &time, 4) &&
            memWrite(reinterpret_cast<void *>(base + clockBefore), &before, 4)) {
            ++skipped;
        }
    }
};

// Movement input can cancel a scene before the gameplay camera takes over.
// Never clear vehicle tasks here.

bool canCancelOnInput(Ped p) {
    return !CAM::IS_SCREEN_FADED_OUT() && p.valid() && ENTITY::DOES_ENTITY_EXIST(p) &&
           !ENTITY::IS_ENTITY_DEAD(p) && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE);
}

// Require a visible player on foot for automatic cancellation.
bool canCancelAutomatically(Ped p) {
    return CAM::IS_SCREEN_FADED_IN() && CAM::IS_GAMEPLAY_CAM_RENDERING() && ENTITY::IS_ENTITY_VISIBLE(p) &&
           ENTITY::IS_ENTITY_ON_SCREEN(p) && PED::IS_PED_ON_FOOT(p);
}

bool keyDown() { // the game may not report its controls during a scene
    DWORD owner = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &owner);
    if (owner != GetCurrentProcessId()) {
        return false;
    }
    for (int k : {int('W'), int('A'), int('S'), int('D'), VK_SPACE}) {
        if (GetAsyncKeyState(k) < 0) {
            return true;
        }
    }
    return false;
}

bool hasMovementInput() { // move, sprint or jump
    auto moved = [](float x) { return x > .3f || x < -.3f; };
    return moved(PAD::GET_CONTROL_NORMAL(0, 0x4D8FB4C1)) || moved(PAD::GET_CONTROL_NORMAL(0, 0xFDA83190)) ||
           PAD::IS_CONTROL_PRESSED(0, 0x8FFC75D6) || PAD::IS_CONTROL_PRESSED(0, 0xD9D0E1C0) || keyDown();
}

struct OpeningAnimation {
    bool initial = false, watching = false;
    ULONGLONG triedAt = 0, movingAt = 0, loadAt = 0;
    int cancelAttempts = 0;
};

void updateOpeningAnimation(OpeningAnimation &o, ULONGLONG t) {
    Ped p = PLAYER::PLAYER_PED_ID();
    if (!canCancelOnInput(p)) {
        o.movingAt = 0;
        return;
    }
    float speed = ENTITY::GET_ENTITY_SPEED(p);
    if (o.initial && canCancelAutomatically(p)) {
        o.initial = false;
        char line[80];
        wsprintfA(line, "QuickStart: character is there, %d ms after the load was seen", int(t - o.loadAt));
        logLine(line);
        if (speed <= .65f) {
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
            logLine("QuickStart: cleared opening player tasks");
            return;
        }
    }
    if (!hasMovementInput()) {
        o.movingAt = 0;
        return;
    }
    if (speed > .8f) { // Stop cancelling tasks after sustained movement.
        if (!o.movingAt) {
            o.movingAt = t;
        } else if (t - o.movingAt >= 300) {
            o = OpeningAnimation{};
            logLine("QuickStart: player is moving, done");
        }
        return;
    }
    o.movingAt = 0;
    // Retry only if movement has not started.
    if (speed >= .3f || (o.triedAt && t - o.triedAt < 800)) {
        return;
    }
    o.triedAt = t;
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    if (++o.cancelAttempts <= 8) {
        char line[160];
        wsprintfA(
            line,
            "QuickStart: you pressed to move, cleared player tasks (game camera %d, on screen %d, on foot %d)",
            CAM::IS_GAMEPLAY_CAM_RENDERING() != 0, ENTITY::IS_ENTITY_ON_SCREEN(p) != 0,
            PED::IS_PED_ON_FOOT(p) != 0);
        logLine(line);
    }
}

void run() {
    if (!ensureHooks()) {
        logLine("QuickStart: disabled - unsupported image or hook conflict");
        for (;;) {
            WAIT(1000);
        }
    }
    bool loadDetected = false;
    bool candidateLogged = false;
    OpeningAnimation opening;
    LoadingWaits waits;
    ULONGLONG loadAt = 0;
    bool shortened = false;
    bool wasLoading = isLoading();
    logLine(wasLoading ? "QuickStart: armed during loading" : "QuickStart: armed outside loading");
    for (;;) {
        bool loadingNow = isLoading();
        AcquireSRWLockExclusive(&lock);
        Selection selection = pending;
        if (!loadingNow) {
            pending = {};
        }
        bool selectionActive = pending.active;
        ReleaseSRWLockExclusive(&lock);
        if (selectionActive && !loadDetected) {
            loadDetected = true;
            candidateLogged = false;
            loadAt = GetTickCount64();
            logLine("QuickStart: opening sequence detected");
        }
        if (selectionActive && selection.count && !candidateLogged) {
            candidateLogged = true;
            logLine("QuickStart: captured scene candidate");
        }
        if (!shortened && selectionActive && selection.count && shortenCameraFlight(selection)) {
            AcquireSRWLockExclusive(&lock);
            pending = {};
            ReleaseSRWLockExclusive(&lock);
            shortened = true;
            waits = LoadingWaits{};
            logLine("QuickStart: shortened opening camera flight");
        } else if (selection.active && !selectionActive) {
            logLine("QuickStart: no matching opening scene");
        } else if (wasLoading && !loadingNow && !selection.active) {
            logLine("QuickStart: loading ended");
        }
        if (loadingNow && shortened) {
            waits.tick();
        }
        if (loadingNow && opening.watching) {
            opening = OpeningAnimation{};
        }
        if (wasLoading && !loadingNow) {
            opening = OpeningAnimation{};
            opening.initial = opening.watching = shortened;
            opening.loadAt = loadAt;
            if (shortened) {
                char line[64];
                wsprintfA(line, "QuickStart: skipped %d of 2 loading waits", waits.skipped);
                logLine(line);
            }
            shortened = false;
            loadDetected = false;
            candidateLogged = false;
            if (opening.watching) {
                logLine("QuickStart: waiting for visible player and gameplay camera");
            }
        }
        if (opening.watching) {
            updateOpeningAnimation(opening, GetTickCount64());
        }
        wasLoading = loadingNow;
        // The creation hooks retain candidates while gameplay polling sleeps.
        WAIT((loadingNow || opening.watching) ? 0 : 100);
    }
}
} // namespace

extern "C" __declspec(dllexport) void ViceHookOnLoad() {
    logLine(ensureHooks() ? "QuickStart: hooks installed at plugin load"
                          : "QuickStart: early setup unavailable, retry on first script tick");
}

BOOL WINAPI DllMain(HMODULE m, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        module = m;
        scriptRegister(m, run);
    } else if (why == DLL_PROCESS_DETACH) {
        scriptUnregister(m);
    }
    return TRUE;
}
