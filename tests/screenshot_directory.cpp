#include <winapi/kernel32.h>
#include <cstdio>
#include <cstring>

int main()
{
    x86::CPU cpu{};
    // Tab's screenshot handler requests a 256-byte Windows directory and exits
    // if the API returns zero. This used to trap before that check could run.
    char buffer[257];
    std::memset(buffer, 'x', sizeof(buffer));
    if (win32::kernel32::GetWindowsDirectoryA(nullptr, cpu, buffer, 256) != 0 ||
        buffer[0] != '\0' || buffer[1] != 'x' || buffer[256] != 'x')
    {
        std::fprintf(stderr, "Screenshot directory lookup must fail safely\n");
        return 1;
    }
    buffer[0] = 'x';
    if (win32::kernel32::GetWindowsDirectoryA(nullptr, cpu, buffer, 0) != 0 ||
        buffer[0] != 'x' ||
        win32::kernel32::GetWindowsDirectoryA(nullptr, cpu, nullptr, 0) != 0)
        return 2;
    return 0;
}
