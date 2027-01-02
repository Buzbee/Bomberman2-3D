#ifndef __BM64_SAVE_STATES_HPP__
#define __BM64_SAVE_STATES_HPP__

#include "librecomp/config.hpp"

// Save states (save_states.cpp).
namespace bm64::save_states {
    // Call once, before the game starts.
    void init();
    // The combo options on the Graphics tab. Call between create_graphics_tab() and recompui::config::finalize().
    void add_graphics_options(recomp::config::Config &graphics);
    // The keys, the controller and the messages. Call once a frame from the main thread.
    void update();
}

#endif
