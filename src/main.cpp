#include "app.h"
#include "common.h"
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Restrict implicit/explicit DLL search to System32 to prevent portable-directory DLL hijacking (CWE-427).
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    // COM is initialized lazily on demand via EnsureComInitialized() so tray-only mode avoids COM/RPC threads.
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    int exitCode = 0;
    {
        keyvoke::AppController app;
        exitCode = app.Run(argc, argv);
    }

    if (argv) LocalFree(argv);
    keyvoke::UninitializeComIfNeeded();
    return exitCode;
}
