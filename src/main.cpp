#include <windows.h>

#include <cstdlib>
#include <thread>
#include <chrono>

#include "core/brand.h"
#include "diagnostics.h"
#include "platform.h"

int run_app();

namespace {

// Brings an existing main window to the foreground even if Windows foreground-lock would refuse SetForegroundWindow.
void bring_to_front(HWND w)
{
    if (!w) return;
    if (IsIconic(w)) ShowWindow(w, SW_RESTORE);
    else ShowWindow(w, SW_SHOW);
    DWORD fg_pid = 0;
    DWORD fg_tid = GetWindowThreadProcessId(GetForegroundWindow(), &fg_pid);
    DWORD my_tid = GetCurrentThreadId();
    bool attached = fg_tid != my_tid && AttachThreadInput(my_tid, fg_tid, TRUE);
    BringWindowToTop(w);
    SetForegroundWindow(w);
    if (attached) AttachThreadInput(my_tid, fg_tid, FALSE);
}

} // namespace

int main()
{
    dbp::diagnostics::install_crash_handler();
    // One window per user session: a second launch just brings the first one forward.
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DbPro.SingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND w = FindWindowW(nullptr, L"Db Pro");
        // The first process may have just created the mutex and not shown its window yet.
        for (int i = 0; i < 20 && !w; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            w = FindWindowW(nullptr, L"Db Pro");
        }
        bring_to_front(w);
        CloseHandle(mutex);
        return 0;
    }

    // The GL renderer shows a blank window on some drivers; software rendering is reliable everywhere.
    if (!std::getenv("SLINT_BACKEND")) _putenv_s("SLINT_BACKEND", "winit-software");

    dbp::diagnostics::begin_session(dbp::platform::data_dir() + "\\logs", dbp::brand::kVersion);
    int rc = 1;
    bool clean = false;
    try {
        rc = run_app();
        clean = true;
    } catch (const std::exception &) {
        dbp::diagnostics::record_caught_exception("event-loop-escape", "std-exception");
    } catch (...) {
        dbp::diagnostics::record_caught_exception("event-loop-escape", "non-std");
    }
    // A run that escaped the event loop did not finish cleanly: keep the marker for next-session diagnostics.
    if (clean) dbp::diagnostics::end_session_clean();
    if (mutex) CloseHandle(mutex);
    return rc;
}
