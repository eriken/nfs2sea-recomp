#ifndef LIB_VIDEOMODE_H_
#define LIB_VIDEOMODE_H_

#include <cstdint>

namespace win32 {
struct VideoViewport { int x, y, width, height; };

// Use the same integer fit for native render-target allocation and display, so
// non-integer scales do not introduce a second resize at presentation time.
inline VideoViewport fitVideoViewport(unsigned pixelsWide, unsigned pixelsHigh,
                                      unsigned contentWide, unsigned contentHigh) {
    VideoViewport result{0, 0, int(pixelsWide), int(pixelsHigh)};
    if (uint64_t(pixelsWide)*contentHigh > uint64_t(pixelsHigh)*contentWide) {
        result.width = int((uint64_t(pixelsHigh)*contentWide + contentHigh/2)/contentHigh);
        result.x = (int(pixelsWide)-result.width)/2;
    } else {
        result.height = int((uint64_t(pixelsWide)*contentHigh + contentWide/2)/contentWide);
        result.y = (int(pixelsHigh)-result.height)/2;
    }
    return result;
}
}
#endif
