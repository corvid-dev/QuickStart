#include <windows.h>
__declspec(dllimport) void invokeTest(void);

int main(void) {
    if (!LoadLibraryW(L".\\QuickStart.asi")) {
        return 20;
    }
    invokeTest();
    return 21;
}
