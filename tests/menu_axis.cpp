#include <lib/menuaxis.h>
#include <cstdio>
#include <cstdlib>

static void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

int main()
{
    win32::MenuAxis axis;
    require(axis.update(9000) == 0, "Resting drift activated navigation");
    require(axis.update(16383) == 0, "Movement below activation threshold triggered navigation");
    require(axis.update(16384) == 1, "Exact positive boundary failed to activate");
    require(axis.update(16383) == 1, "Small movement released an active direction");
    require(axis.update(10000) == 1, "Hysteresis failed to hold a direction");
    require(axis.update(9830) == 0, "Exact release boundary failed to release");
    require(axis.update(30000) == 1, "Old threshold failed to activate");
    require(axis.update(32767) == 1, "Full travel lost the active direction");
    require(axis.update(-16384) == -1, "Direct reversal failed to switch direction");
    require(axis.update(-10000) == -1, "Negative hysteresis failed");
    require(axis.update(-9830) == 0, "Negative release boundary failed");
    require(axis.update(-23170) == -1, "Full diagonal failed to activate vertically");
    require(axis.update(0) == 0, "Neutral/disconnect failed to release");
    require(axis.update(-30000) == -1 && axis.update(-32768) == -1,
            "Old negative boundary lost navigation");
    win32::MenuAxis otherAxis;
    require(otherAxis.update(0) == 0, "Axis state leaked between axes");
}
