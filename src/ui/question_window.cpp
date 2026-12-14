// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the question window and answers it once.

#include "ui/question_window.h"

#include <cstddef>
#include <memory>
#include <utility>

#include "ui/gtkx/signal.h"
#include "ui/window_title.h"

namespace vermilion::ui {
namespace {

// The window's geometry and text wrapping, the same as the check-box question's.
constexpr int kWindowWidth = 420;
constexpr int kMargin = 18;
constexpr int kBoxSpacing = 12;
constexpr int kButtonSpacing = 6;
constexpr int kWrapChars = 48;

// The question's state, shared by every handler of the window through a shared_ptr that the
// handlers capture by value; it is freed with the window, when GTK frees the handlers.
struct State {
    QuestionAnswer on_answer;
    GtkWindow* window = nullptr; // borrowed
    GtkWidget* check = nullptr;  // borrowed; null when there is no check box
    int last = 0;                // the place of the last button
    bool answered = false;
};

// Answers the question once and closes the window. Every way out (a button, Escape, the title bar)
// goes through here, so on_answer runs exactly once.
void answer(State& state, int button) {
    if (state.answered) {
        return;
    }
    state.answered = true;
    const bool ticked = button != state.last && state.check != nullptr &&
                        gtk_check_button_get_active(GTK_CHECK_BUTTON(state.check)) != FALSE;
    QuestionAnswer callback = std::move(state.on_answer);
    GtkWindow* window = state.window;
    // After this the window and its handlers are gone; touch only the locals copied above.
    gtk_window_destroy(window);
    if (callback) {
        callback(button, ticked);
    }
}

// Builds the message or the detail line (the message carries the css class, the detail does not).
GtkWidget* make_label(const std::string& text, bool message_line) {
    GtkWidget* label = gtk_label_new(text.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(label), kWrapChars);
    if (message_line) {
        gtk_widget_add_css_class(label, "vm-ask-message");
    }
    return label;
}

// The empty modal window over parent, with its title, size and css classes.
GtkWindow* make_window(GtkWindow* parent) {
    GtkWindow* window = GTK_WINDOW(gtk_window_new()); // GTK owns it; borrowed here
    gtk_window_set_title(window, shown_name());
    gtk_window_set_transient_for(window, parent);
    gtk_window_set_modal(window, TRUE);
    gtk_window_set_destroy_with_parent(window, TRUE);
    gtk_window_set_resizable(window, FALSE);
    gtk_window_set_default_size(window, kWindowWidth, -1);
    gtk_widget_add_css_class(GTK_WIDGET(window), "vm-main");
    gtk_widget_add_css_class(GTK_WIDGET(window), "vm-ask");
    return window;
}

// The vertical box that holds the whole question, with its margins (floating; the window takes it
// over).
GtkWidget* make_content_box() {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, kBoxSpacing);
    gtk_widget_set_margin_top(box, kMargin);
    gtk_widget_set_margin_bottom(box, kMargin);
    gtk_widget_set_margin_start(box, kMargin);
    gtk_widget_set_margin_end(box, kMargin);
    return box;
}

// The buttons, left to right, right-aligned in one box; `last` comes out as the last button.
GtkWidget* make_buttons(const std::vector<std::string>& labels, const std::shared_ptr<State>& state,
                        GtkWidget*& last) {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, kButtonSpacing);
    gtk_widget_set_halign(box, GTK_ALIGN_END);
    for (std::size_t i = 0; i < labels.size(); ++i) {
        GtkWidget* button = gtk_button_new_with_label(labels[i].c_str());
        gtk_box_append(GTK_BOX(box), button);
        const int place = static_cast<int>(i);
        gtkx::connect<void(GtkButton*)>(button, "clicked", [state, place](GtkButton*) {
            answer(*state, place);
        }).detach();
        last = button;
    }
    return box;
}

// The title bar's close button answers the last button.
void connect_close(const std::shared_ptr<State>& state) {
    gtkx::connect<gboolean(GtkWindow*)>(state->window, "close-request",
                                        [state](GtkWindow*) -> gboolean {
                                            answer(*state, state->last);
                                            return TRUE;
                                        })
        .detach();
}

// Escape answers the last button. The controller runs in the capture phase, so no widget below the
// window can take the key first.
void connect_escape(const std::shared_ptr<State>& state) {
    GtkEventController* keys = gtk_event_controller_key_new(); // floating; the window takes it over
    gtk_event_controller_set_name(keys, kQuestionKeys);
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    gtkx::connect<gboolean(GtkEventControllerKey*, guint, guint, GdkModifierType)>(
        keys, "key-pressed",
        [state](GtkEventControllerKey*, guint keyval, guint, GdkModifierType) -> gboolean {
            if (keyval == GDK_KEY_Escape) {
                answer(*state, state->last);
                return TRUE;
            }
            return FALSE;
        })
        .detach();
    gtk_widget_add_controller(GTK_WIDGET(state->window), keys);
}

} // namespace

GtkWindow* ask_question(GtkWindow* parent, const Question& question, QuestionAnswer on_answer) {
    std::vector<std::string> labels = question.buttons;
    if (labels.empty()) {
        labels.push_back("Close");
    }

    GtkWindow* window = make_window(parent);
    GtkWidget* box = make_content_box();
    gtk_box_append(GTK_BOX(box), make_label(question.message, true));
    if (!question.detail.empty()) {
        gtk_box_append(GTK_BOX(box), make_label(question.detail, false));
    }

    auto state = std::make_shared<State>();
    state->on_answer = std::move(on_answer);
    state->window = window;
    state->last = static_cast<int>(labels.size()) - 1;
    if (!question.check_label.empty()) {
        state->check = gtk_check_button_new_with_label(question.check_label.c_str()); // not ticked
        gtk_box_append(GTK_BOX(box), state->check);
    }

    GtkWidget* last = nullptr;
    gtk_box_append(GTK_BOX(box), make_buttons(labels, state, last));
    gtk_window_set_child(window, box);

    // The last button is the default button and has the focus at first, so Enter never goes ahead.
    gtk_window_set_default_widget(window, last);
    gtk_widget_grab_focus(last);

    connect_close(state);
    connect_escape(state);
    gtk_window_present(window);
    return window;
}

} // namespace vermilion::ui
