#pragma once

namespace win32
{
// Menu navigation uses a lower activation threshold than full stick travel.
// Keep a direction held until it crosses the smaller release threshold.
class MenuAxis
{
public:
    static constexpr int pressThreshold = 16384;
    static constexpr int releaseThreshold = 9830;

    int update(int value)
    {
        if (value >= pressThreshold)
            m_direction = 1;
        else if (value <= -pressThreshold)
            m_direction = -1;
        else if ((m_direction > 0 && value <= releaseThreshold) ||
                 (m_direction < 0 && value >= -releaseThreshold))
            m_direction = 0;
        return m_direction;
    }

private:
    int m_direction = 0;
};
}
