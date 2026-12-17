#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#ifdef _MSC_VER
#include <crtdbg.h>
#endif

#include "harness.hpp"

namespace {

constexpr wchar_t child_variable[] = L"ABORT_CHECK";
constexpr DWORD aborted_exit_code = 3;
constexpr int lived_exit_code = 1;

std::string current_test;
int abort_checks = 0;

class abort_check_listener : public Catch::EventListenerBase {
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testCasePartialStarting(const Catch::TestCaseInfo& info, std::uint64_t) override {
        current_test = info.name;
        abort_checks = 0;
    }
};

struct child_request {
    int check = 0;
    HANDLE reached = nullptr;
};

child_request requested_check() {
    wchar_t value[64];
    const DWORD length = ::GetEnvironmentVariableW(child_variable, value, 64);

    if (length == 0 || length >= 64) {
        return {};
    }

    wchar_t* rest = nullptr;
    const long check = std::wcstol(value, &rest, 10);
    const unsigned long long handle = *rest == L'|' ? std::wcstoull(rest + 1, nullptr, 10) : 0;
    return {static_cast<int>(check), reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(handle))};
}

void quiet_abort() {
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOALIGNMENTFAULTEXCEPT | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

#if defined(_MSC_VER) || defined(__MINGW32__)
    _set_error_mode(_OUT_TO_STDERR);
#endif

#ifdef _MSC_VER
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    (void)_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    (void)_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
}

std::wstring widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }

    const int length = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::wstring quote_argument(const std::wstring& argument) {
    std::wstring result = L"\"";
    std::size_t backslashes = 0;

    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }

        result.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
        backslashes = 0;
        result.push_back(c);
    }

    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::wstring test_spec(const std::string& name) {
    std::wstring spec;

    for (const wchar_t c : widen(name)) {
        if (std::wcschr(L"\\,[]~*\"", c) != nullptr) {
            spec.push_back(L'\\');
        }

        spec.push_back(c);
    }

    return spec;
}

class handle {
public:
    explicit handle(HANDLE value) : value_(value) {}
    handle(const handle&) = delete;
    handle& operator=(const handle&) = delete;

    ~handle() {
        if (valid()) {
            ::CloseHandle(value_);
        }
    }

    HANDLE get() const { return value_; }
    bool valid() const { return value_ != nullptr && value_ != INVALID_HANDLE_VALUE; }

private:
    HANDLE value_;
};

bool aborts_in_new_process(int check) {
    std::wstring executable(32768, L'\0');
    const DWORD length = ::GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));

    if (length == 0 || length == executable.size()) {
        return false;
    }

    executable.resize(length);

    SECURITY_ATTRIBUTES inheritable = {sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    const handle reached(::CreateEventW(&inheritable, TRUE, FALSE, nullptr));
    const handle null_device(::CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING, 0, nullptr));

    if (!reached.valid() || !null_device.valid()) {
        return false;
    }

    std::wstring command_line = quote_argument(executable) + L" " + quote_argument(test_spec(current_test));
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = null_device.get();
    startup.hStdError = null_device.get();

    const std::wstring request = std::to_wstring(check) + L"|" + std::to_wstring(reinterpret_cast<std::uintptr_t>(reached.get()));
    ::SetEnvironmentVariableW(child_variable, request.c_str());
    PROCESS_INFORMATION process{};
    const BOOL started = ::CreateProcessW(executable.c_str(), command_line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process);
    ::SetEnvironmentVariableW(child_variable, nullptr);

    if (!started) {
        return false;
    }

    const handle child(process.hProcess);
    ::CloseHandle(process.hThread);
    ::WaitForSingleObject(child.get(), INFINITE);
    DWORD exit_code = 0;

    if (!::GetExitCodeProcess(child.get(), &exit_code)) {
        return false;
    }

    return ::WaitForSingleObject(reached.get(), 0) == WAIT_OBJECT_0 && exit_code == aborted_exit_code;
}

}

CATCH_REGISTER_LISTENER(abort_check_listener)

namespace aqr::test::detail {

bool aborts_in_child(void (*action)(void*), void* context) {
    const int check = ++abort_checks;
    const child_request request = requested_check();

    if (request.check == 0) {
        return aborts_in_new_process(check);
    }

    if (check != request.check) {
        return true;
    }

    quiet_abort();
    std::signal(SIGABRT, SIG_DFL);
    ::SetEvent(request.reached);
    action(context);
    std::fflush(nullptr);
    std::_Exit(lived_exit_code);
}

}
