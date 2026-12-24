// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// EditorPage::apply_look: the scheme, the current line, the tab, the font class, auto-indent, the
// bracket shading, typewriter mode and the colour of the misspelt words' dots of the view; and
// what the Tab key types.

#include "ui/editor_page.h"

#include "ui/editor_scheme.h"
#include "ui/editor_text_view.h"
#include "ui/font_css.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

void EditorPage::apply_look(const EditorLook& look) {
    GtkSourceStyleScheme* scheme = editor_scheme(look.dark); // borrowed; may be null
    if (scheme != nullptr) {
        gtk_source_buffer_set_style_scheme(buffer_, scheme);
    }
    gtk_source_view_set_highlight_current_line(view_, look.highlight_current_line ? TRUE : FALSE);
    gtk_source_view_set_tab_width(view_, static_cast<guint>(look.tab_width));
    indent_with_ = look.indent_with;
    set_tab_key();
    gtk_source_view_set_auto_indent(view_, look.auto_indent ? TRUE : FALSE);
    gtk_source_buffer_set_highlight_matching_brackets(
        buffer_, look.highlight_matching_brackets ? TRUE : FALSE);
    typewriter_->set(look.typewriter_mode, look.typewriter_click);
    gtk_widget_add_css_class(GTK_WIDGET(view_), kEditorFontClass);
    GdkRGBA misspelt{};
    gdk_rgba_parse(&misspelt, look.dark ? kMisspeltDark : kMisspeltLight);
    editor_text_view_set_underline_colour(GTK_WIDGET(view_), misspelt);
}

// The first part of the text, as many characters as core/indent_style.h looks at in bytes.
void EditorPage::look_at_indent() {
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_start_iter(text, &start);
    gtk_text_buffer_get_iter_at_offset(text, &end, static_cast<int>(kIndentLookBytes));
    indented_with_ =
        indent_style_of(gtkx::take_string(gtk_text_buffer_get_text(text, &start, &end, TRUE)));
    set_tab_key();
}

void EditorPage::set_tab_key() {
    GtkSourceLanguage* language = gtk_source_buffer_get_language(buffer_); // borrowed
    const std::string id = language != nullptr ? gtk_source_language_get_id(language) : "";
    const IndentStyle style = indent_style_for(id, indented_with_, indent_with_);
    gtk_source_view_set_insert_spaces_instead_of_tabs(view_, style == IndentStyle::Spaces);
}

} // namespace vermilion::ui
