#ifndef __BM64_SAVE_STATE_HOST_HPP__
#define __BM64_SAVE_STATE_HOST_HPP__

#include <cstdint>
#include <span>
#include <vector>

// What a save state needs of the game's host side, which the runtime's state doesn't hold. All of these are only
// called at a save state safe point.
namespace bm64u2 {
    // The process coroutines (scheduler.cpp). False while one is running, when a state can't be taken or loaded.
    // Appends to `key` what has to be the same for a state to load (each process, and where its coroutine waits),
    // and to `registers` each one's registers.
    bool save_state_processes(std::vector<uint8_t>& key, std::vector<uint8_t>& registers);
    // Puts a state's registers back, with the same processes as save_state_processes gave for its key.
    void load_state_processes(std::span<const uint8_t> registers);

    // Appends which module each TLB window holds (overlay_switch.cpp).
    void save_state_modules(std::vector<uint8_t>& key);
    // Appends the TLB's entries (tlb.cpp).
    void save_state_tlb(std::vector<uint8_t>& key);
}

#endif
