// Notices: a line in the top left corner for a few seconds, one at a time (a save state saved or loaded). Any thread
// may call bm64::notices::show; the main thread shows them (update).
//
// It's a recompui context of its own that takes no input and no mouse, so the game and the menus work as before. The
// lines wait for the game to start: recompui shows the launcher only while no context is shown.
#include "notices.hpp"

#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>

#include "recompui/recompui.h"
#include "elements/ui_label.h"
#include "ultramodern/ultramodern.hpp"

namespace {
    using clock = std::chrono::steady_clock;
    constexpr auto notice_time = std::chrono::seconds(5);

    std::mutex notices_mutex;
    std::deque<std::string> waiting;

    bool created = false;
    recompui::ContextId context = recompui::ContextId::null();
    recompui::Label* label = nullptr;
    std::string shown_text;
    clock::time_point shown_until;

    void create() {
        context = recompui::create_context();
        context.open();
        context.set_captures_input(false);
        context.set_captures_mouse(false);
        recompui::Element* box = context.create_element<recompui::Element>(context.get_root_element());
        box->set_position(recompui::Position::Absolute);
        box->set_top(8.0f);
        box->set_left(8.0f);
        box->set_padding_left(10.0f);
        box->set_padding_right(10.0f);
        box->set_padding_top(4.0f);
        box->set_padding_bottom(4.0f);
        box->set_border_radius(6.0f);
        box->set_background_color(recompui::theme::color::BGOverlay);
        label = context.create_element<recompui::Label>(box, "", recompui::LabelStyle::Normal);
        context.close();
        created = true;
    }

}

void bm64::notices::show(const std::string& text) {
    std::printf("[notice] %s\n", text.c_str());
    std::fflush(stdout);
    std::lock_guard lock{ notices_mutex };
    waiting.push_back(text);
}

void bm64::notices::update() {
    if (!ultramodern::is_game_started()) {
        return;
    }
    const clock::time_point now = clock::now();
    if (!shown_text.empty() && now < shown_until) {
        return;
    }
    std::string next;
    {
        std::lock_guard lock{ notices_mutex };
        if (!waiting.empty()) {
            next = waiting.front();
            waiting.pop_front();
        }
    }
    if (!created) {
        if (next.empty()) {
            return;
        }
        create();
    }
    if (next.empty()) {
        if (!shown_text.empty()) {
            recompui::hide_context(context);
            shown_text.clear();
        }
        return;
    }
    shown_text = next;
    shown_until = now + notice_time;
    context.open();
    label->set_text(shown_text);
    context.close();
    if (!recompui::is_context_shown(context)) {
        recompui::show_context(context, "");
    }
}
