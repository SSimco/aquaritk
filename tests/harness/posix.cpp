#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <iostream>

#include "harness.hpp"

namespace aqr::test::detail {

bool aborts_in_child(void (*action)(void*), void* context) {
    std::cout.flush();
    std::cerr.flush();
    const pid_t child = fork();

    if (child == 0) {
        const rlimit no_core{0, 0};
        setrlimit(RLIMIT_CORE, &no_core);
        close(STDERR_FILENO);
        std::signal(SIGABRT, SIG_DFL);
        action(context);
        _exit(0);
    }

    int status = 0;
    return child > 0 && waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

}
