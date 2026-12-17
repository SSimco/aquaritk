#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdlib.h>

int main(int argc, char** argv);

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous_instance, LPSTR command_line, int show) {
    (void)instance;
    (void)previous_instance;
    (void)command_line;
    (void)show;
    return main(__argc, __argv);
}
