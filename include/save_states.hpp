#ifndef __BM64_SAVE_STATES_HPP__
#define __BM64_SAVE_STATES_HPP__

// Save states (save_states.cpp): F5 saves, F7 loads.
namespace bm64::save_states {
    // Call once, before the game starts.
    void init();
    // The keys and the messages. Call once a frame from the main thread.
    void update();
}

#endif
