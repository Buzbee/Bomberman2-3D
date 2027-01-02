#ifndef __BM64_NOTICES_HPP__
#define __BM64_NOTICES_HPP__

#include <string>

namespace bm64::notices {
    // A line in the top left corner for a few seconds. Any thread.
    void show(const std::string& text);
    // Shows what is waiting. Call once a frame from the main thread.
    void update();
}

#endif
