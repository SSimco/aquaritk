export module aqr.platform:wait;

import std;

namespace aqr {

/**
    A borrowed POSIX file descriptor and the readiness conditions to wait for.
    Keep the descriptor open for the duration of the wait.
*/
export struct posix_wait_source {
    int fd = -1;
    bool read = true;
    bool write = false;
};

/** A borrowed Win32 `HANDLE`. Keep it valid for the duration of the wait. */
export struct win32_wait_source {
    void* handle = nullptr;
};

/** A native resource that the event loop can wait on. */
export using wait_source = std::variant<posix_wait_source, win32_wait_source>;

}
