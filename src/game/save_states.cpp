// Save states: Save State writes the game to savestates/quick.state beside the settings, Load State loads it back.
// They are bound in the Controls tab's Hotkeys section: F5 and F7 on the keyboard by default, and on a controller both
// triggers save and both bumpers load. The two controller slots of an action make a two-button combo, pressed at the
// same time or by holding the first button and then pressing the second (Graphics: the combo options).
//
// They work within one area. A recompiled game's threads, and this game's process coroutines, hold where they are in
// the code on native stacks, which aren't saved. So a state is taken while every thread and process waits, and loads
// only when the same modules are loaded and the same threads and processes wait at the same places. Elsewhere the load
// is refused, and nothing changes. The runtime's part is told in ultramodern/save_states.hpp
// (runtime-patches/N64ModernRuntime-save-states.patch); the game's is save_state_host.hpp.
//
// A state holds the game's memory, the registers and the clock, not the game's own save file. It loads only in the
// build that took it.
//
// The file: "BM64STAT", the file's version (u32), then three blocks, each a u32 length and its bytes: what has to
// match (save_state_host.hpp's key), the processes' registers, and the runtime's state.
#include "save_states.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include "librecomp/game.hpp"
#include "librecomp/save_states.hpp"
#include "ultramodern/save_states.hpp"
#include "ultramodern/ultramodern.hpp"
#include "recompinput/input_state.h"
#include "recompinput/profiles.h"
#include "recompinput/recompinput.h"

#include "notices.hpp"
#include "save_state_host.hpp"

namespace {
    using clock = std::chrono::steady_clock;

    constexpr char file_magic[8] = { 'B', 'M', '6', '4', 'S', 'T', 'A', 'T' };
    constexpr uint32_t file_version = 1;
    // How long a save or a load keeps trying for a moment it can be done at.
    constexpr auto give_up_after = std::chrono::seconds(5);

    enum class Request { None, Save, Load };

    // Guards what follows: the safe point is on a game thread, the keys on the main one.
    std::mutex mutex;
    Request request = Request::None;
    clock::time_point requested_at;
    std::vector<uint8_t> load_key, load_registers, load_state;
    std::string last_failure;

    // How each action's controller combo is pressed.
    enum class ComboStyle { Together, HoldFirst };
    enum ActionIndex { action_save, action_load, action_count };
    std::atomic<int> combo_styles[action_count] = {};

    // How long apart two buttons can go down and still be at the same time, and how long the first is held before
    // the second goes down in the other style (ms).
    constexpr int64_t combo_window_ms = 150;

    struct ActionState {
        recompinput::GameInput input;
        bool key_was_down = false;
        bool single_was_down[2] = {};
        bool down[2] = {};
        int64_t down_at[2] = {};
        bool both_was_down = false;
    };

    bool is_controller_field(const recompinput::InputField& field) {
        return field.input_type == recompinput::InputType::ControllerDigital ||
            field.input_type == recompinput::InputType::ControllerAnalog;
    }

    // Whether the action fires this frame: a key of its keyboard bindings going down, or its controller binding
    // going down (a single button), or its combo (both slots) completed in the style set.
    bool action_fires(ActionState& state, ComboStyle style, int64_t now_ms) {
        bool fire = false;

        const int keyboard_profile = recompinput::profiles::get_sp_keyboard_profile_index();
        bool key_down = false;
        if (keyboard_profile >= 0) {
            for (size_t i = 0; i < recompinput::num_bindings_per_input; i++) {
                const recompinput::InputField& field = recompinput::profiles::get_input_binding(keyboard_profile, state.input, i);
                if (field.input_type == recompinput::InputType::Keyboard && recompinput::get_input_digital(0, field)) {
                    key_down = true;
                }
            }
        }
        if (key_down && !state.key_was_down) {
            fire = true;
        }
        state.key_was_down = key_down;

        const int controller_profile = recompinput::profiles::get_sp_controller_profile_index();
        recompinput::InputField fields[2];
        bool bound[2] = {};
        if (controller_profile >= 0) {
            for (size_t i = 0; i < 2; i++) {
                fields[i] = recompinput::profiles::get_input_binding(controller_profile, state.input, i);
                bound[i] = is_controller_field(fields[i]);
            }
        }
        bool pressed[2] = {};
        for (size_t i = 0; i < 2; i++) {
            pressed[i] = bound[i] && recompinput::get_input_digital(0, fields[i]);
        }

        if (bound[0] && bound[1]) {
            // A combo. It's judged when both are down at last: the later button's press.
            for (size_t i = 0; i < 2; i++) {
                if (pressed[i] && !state.down[i]) {
                    state.down_at[i] = now_ms;
                }
                state.down[i] = pressed[i];
            }
            const bool both = pressed[0] && pressed[1];
            if (both && !state.both_was_down) {
                const int64_t gap = state.down_at[1] - state.down_at[0];
                const bool ok = (style == ComboStyle::Together) ? (gap <= combo_window_ms && gap >= -combo_window_ms) : (gap >= combo_window_ms);
                if (ok) {
                    fire = true;
                }
            }
            state.both_was_down = both;
            state.single_was_down[0] = state.single_was_down[1] = false;
        }
        else {
            // One button, or none: either slot's press is the action.
            for (size_t i = 0; i < 2; i++) {
                if (pressed[i] && !state.single_was_down[i]) {
                    fire = true;
                }
                state.single_was_down[i] = pressed[i];
                state.down[i] = false;
            }
            state.both_was_down = false;
        }
        return fire;
    }

    std::filesystem::path state_path() {
        return recomp::get_config_path() / "savestates" / "quick.state";
    }

    void finish() {
        request = Request::None;
        ultramodern::save_states::set_safe_points_wanted(false);
    }

    void put_block(std::vector<uint8_t>& out, const std::vector<uint8_t>& block) {
        const uint32_t size = (uint32_t)block.size();
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&size);
        out.insert(out.end(), bytes, bytes + sizeof(size));
        out.insert(out.end(), block.begin(), block.end());
    }

    bool get_block(const std::vector<uint8_t>& in, size_t& at, std::vector<uint8_t>& block) {
        uint32_t size = 0;
        if (at + sizeof(size) > in.size()) {
            return false;
        }
        std::memcpy(&size, in.data() + at, sizeof(size));
        at += sizeof(size);
        if (size > in.size() - at) {
            return false;
        }
        block.assign(in.begin() + at, in.begin() + at + size);
        at += size;
        return true;
    }

    // To a temporary file first, so the state is never left half written.
    bool write_state(const std::vector<uint8_t>& key, const std::vector<uint8_t>& registers, const std::vector<uint8_t>& state) {
        std::vector<uint8_t> out(file_magic, file_magic + sizeof(file_magic));
        const uint8_t* version = reinterpret_cast<const uint8_t*>(&file_version);
        out.insert(out.end(), version, version + sizeof(file_version));
        put_block(out, key);
        put_block(out, registers);
        put_block(out, state);

        std::error_code ec;
        std::filesystem::create_directories(state_path().parent_path(), ec);
        std::filesystem::path temporary = state_path();
        temporary += ".new";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<const char*>(out.data()), (std::streamsize)out.size());
            if (!file.good()) {
                return false;
            }
        }
        std::filesystem::rename(temporary, state_path(), ec);
        return !ec;
    }

    // Reads the state's file into load_*. False, with why.
    bool read_state(std::string& error) {
        std::ifstream file(state_path(), std::ios::binary);
        if (!file.good()) {
            error = "there is no saved state";
            return false;
        }
        const std::vector<uint8_t> data{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
        uint32_t version = 0;
        size_t at = sizeof(file_magic) + sizeof(version);
        if (data.size() < at || std::memcmp(data.data(), file_magic, sizeof(file_magic)) != 0) {
            error = "the file isn't a save state";
            return false;
        }
        std::memcpy(&version, data.data() + sizeof(file_magic), sizeof(version));
        if (version != file_version || !get_block(data, at, load_key) || !get_block(data, at, load_registers) ||
            !get_block(data, at, load_state)) {
            error = "the file is damaged or from another version";
            return false;
        }
        if (!recomp::save_states::same_build(load_state)) {
            error = "it was saved by another version of the program";
            return false;
        }
        return true;
    }

    // The safe point, on a game thread.
    void on_safe_point(uint8_t* rdram) {
        std::lock_guard lock{ mutex };
        if (request == Request::None) {
            return;
        }
        std::vector<uint8_t> key, registers;
        if (!bm64u2::save_state_processes(key, registers)) {
            last_failure = "a game process is running";
            return;
        }
        bm64u2::save_state_modules(key);
        bm64u2::save_state_tlb(key);

        if (request == Request::Save) {
            std::vector<uint8_t> state;
            if (!recomp::save_states::capture(rdram, state, last_failure)) {
                return;
            }
            if (write_state(key, registers, state)) {
                bm64::notices::show("State saved");
            }
            else {
                bm64::notices::show("Couldn't save the state: the file couldn't be written");
            }
            finish();
            return;
        }

        if (key != load_key) {
            last_failure = "the game isn't where it was (load it in the same area)";
            return;
        }
        switch (recomp::save_states::restore(rdram, load_state, last_failure)) {
        case recomp::save_states::LoadResult::Loaded:
            bm64u2::load_state_processes(load_registers);
            bm64::notices::show("State loaded");
            finish();
            break;
        case recomp::save_states::LoadResult::Invalid:
            bm64::notices::show("Couldn't load the state: " + last_failure);
            finish();
            break;
        case recomp::save_states::LoadResult::NotNow:
            break;
        }
    }

    void ask(Request wanted) {
        std::lock_guard lock{ mutex };
        if (request != Request::None) {
            return;
        }
        if (wanted == Request::Load) {
            std::string error;
            if (!read_state(error)) {
                bm64::notices::show("Couldn't load the state: " + error);
                return;
            }
        }
        request = wanted;
        requested_at = clock::now();
        last_failure = "the game never reached a moment it could be done at";
        ultramodern::save_states::set_safe_points_wanted(true);
    }
}

void bm64::save_states::init() {
    ultramodern::save_states::set_safe_point_callback(on_safe_point);
}

void bm64::save_states::update() {
    static ActionState save_action{ recompinput::GameInput::SAVE_STATE };
    static ActionState load_action{ recompinput::GameInput::LOAD_STATE };
    const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now().time_since_epoch()).count();
    // Read every frame, so a button held through a menu doesn't count as a new press after it.
    const bool active = ultramodern::is_game_started() && !recompinput::game_input_disabled();
    const bool save = action_fires(save_action, static_cast<ComboStyle>(combo_styles[action_save].load()), now_ms);
    const bool load = action_fires(load_action, static_cast<ComboStyle>(combo_styles[action_load].load()), now_ms);

    if (ultramodern::is_game_started()) {
        if (active && save) {
            ask(Request::Save);
        }
        if (active && load) {
            ask(Request::Load);
        }

        std::lock_guard lock{ mutex };
        if (request != Request::None && clock::now() - requested_at > give_up_after) {
            bm64::notices::show(std::string(request == Request::Save ? "Couldn't save the state: " : "Couldn't load the state: ") + last_failure);
            finish();
        }
    }
    bm64::notices::update();
}

void bm64::save_states::add_graphics_options(recomp::config::Config& graphics) {
    enum class Combo { Together, HoldFirst };
    static const std::vector<recomp::config::ConfigOptionEnumOption> choices = {
        { Combo::Together, "Together", "Together" },
        { Combo::HoldFirst, "Hold First", "Hold First" },
    };
    struct ComboOption {
        const char* key;
        const char* name;
        int action;
    };
    static const ComboOption options[] = {
        { "save_state_combo", "Save State Combo", action_save },
        { "load_state_combo", "Load State Combo", action_load },
    };
    for (const ComboOption& option : options) {
        graphics.add_enum_option(
            option.key,
            option.name,
            "How the controller combo is pressed, when both controller slots of the action are bound in the Controls "
            "tab's Hotkeys section.<br/><b>Together:</b> both buttons go down at the same time. <b>Hold First:</b> hold "
            "the first button, then press the second. One button alone just presses it.",
            choices,
            Combo::Together
        );
        const int action = option.action;
        graphics.add_option_change_callback(option.key,
            [action](recomp::config::ConfigValueVariant current, recomp::config::ConfigValueVariant,
                     recomp::config::OptionChangeContext) {
                combo_styles[action] = static_cast<int>(std::get<uint32_t>(current));
            });
    }
}
