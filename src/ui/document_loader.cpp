// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Runs GtkSourceFileLoader with a single candidate encoding, on bytes in memory or on the file's
// path, and sorts its result into an Outcome.

#include "ui/document_loader.h"

#include <memory>
#include <utility>

#include "ui/gtkx/bytes.h"

namespace vermilion::ui {

// Full references from _new (not floating).
DocumentLoader::DocumentLoader(GtkSourceBuffer* buffer, GtkSourceFile* file, TextEncoding encoding,
                               Callbacks callbacks)
    : callbacks_(std::move(callbacks)),
      cancellable_(gtkx::ObjectPtr<GCancellable>::adopt(g_cancellable_new())),
      loader_(
          gtkx::ObjectPtr<GtkSourceFileLoader>::adopt(gtk_source_file_loader_new(buffer, file))),
      file_(file) {
    start(encoding, &DocumentLoader::on_progress);
}

// The loader gets the file's location as well as the stream: GtkSourceView 5.12 names the location
// at the end of every load and logs a critical warning when it has none. It reports no progress
// for a stream, whose size it does not know, so a timer looks at how far the stream has been read
// (a memory stream is read on the main loop).
DocumentLoader::DocumentLoader(GtkSourceBuffer* buffer, GtkSourceFile* file,
                               std::shared_ptr<const std::string> bytes, TextEncoding encoding,
                               Callbacks callbacks, unsigned progress_ms)
    : callbacks_(std::move(callbacks)),
      cancellable_(gtkx::ObjectPtr<GCancellable>::adopt(g_cancellable_new())), file_(file),
      location_(gtkx::ObjectPtr<GFile>::ref(gtk_source_file_get_location(file))),
      total_(bytes ? bytes->size() : 0), progress_ms_(progress_ms) {
    std::unique_ptr<GBytes, decltype(&g_bytes_unref)> shared(gtkx::share_bytes(std::move(bytes)),
                                                             &g_bytes_unref);
    stream_ =
        gtkx::ObjectPtr<GInputStream>::adopt(g_memory_input_stream_new_from_bytes(shared.get()));
    loader_ = gtkx::ObjectPtr<GtkSourceFileLoader>::adopt(GTK_SOURCE_FILE_LOADER(
        g_object_new(GTK_SOURCE_TYPE_FILE_LOADER, "buffer", buffer, "file", file, "location",
                     location_.get(), "input-stream", stream_.get(), nullptr)));
    start(encoding, nullptr);
    ticker_.start(progress_ms_, [this] { tick(); });
}

DocumentLoader::~DocumentLoader() {
    g_cancellable_cancel(cancellable_.get());
}

// The candidate list is copied by the loader, so a one-element list on the stack is enough. The
// progress callback gets its own ticket only when there is one.
void DocumentLoader::start(TextEncoding encoding, GFileProgressCallback progress) {
    const GtkSourceEncoding* source_encoding =
        gtk_source_encoding_get_from_charset(charset_name(encoding)); // borrowed, static
    GSList candidates = {const_cast<GtkSourceEncoding*>(source_encoding), nullptr};
    if (source_encoding != nullptr) {
        gtk_source_file_loader_set_candidate_encodings(loader_.get(), &candidates);
    }
    gtk_source_file_loader_load_async(
        loader_.get(), G_PRIORITY_DEFAULT, cancellable_.get(), progress,
        progress != nullptr ? guard_.ticket() : nullptr,
        progress != nullptr ? &gtkx::AsyncGuard<DocumentLoader>::free_ticket : nullptr,
        &DocumentLoader::on_loaded, guard_.ticket());
}

void DocumentLoader::report(goffset current, goffset total) {
    if (total <= 0) {
        return;
    }
    int percent = static_cast<int>(current >= total ? 100 : current * 100 / total);
    if (percent != percent_) {
        percent_ = percent;
        callbacks_.progress(percent);
    }
}

// The timer is started again before the report, so it keeps running whatever the callback does.
void DocumentLoader::tick() {
    ticker_.start(progress_ms_, [this] { tick(); });
    report(g_seekable_tell(G_SEEKABLE(stream_.get())), static_cast<goffset>(total_));
}

void DocumentLoader::on_progress(goffset current, goffset total, gpointer ticket) {
    DocumentLoader* self = gtkx::AsyncGuard<DocumentLoader>::peek(ticket);
    if (self != nullptr) {
        self->report(current, total);
    }
}

void DocumentLoader::on_loaded(GObject* source, GAsyncResult* result, gpointer ticket) {
    GError* raw = nullptr;
    gboolean ok = gtk_source_file_loader_load_finish(GTK_SOURCE_FILE_LOADER(source), result, &raw);
    std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
    DocumentLoader* self = gtkx::AsyncGuard<DocumentLoader>::take(ticket);
    if (self == nullptr) {
        return;
    }
    Outcome outcome = Outcome::Loaded;
    std::string message;
    if (!ok) {
        bool fallback = error && error->domain == GTK_SOURCE_FILE_LOADER_ERROR &&
                        error->code == GTK_SOURCE_FILE_LOADER_ERROR_CONVERSION_FALLBACK;
        outcome = fallback ? Outcome::LoadedWithInvalidBytes : Outcome::Failed;
        message = error ? error->message : "Unknown error";
    }
    self->ticker_.stop();
    if (self->location_.get() != nullptr) {
        gtk_source_file_set_location(self->file_, self->location_.get());
    }
    // The callback may destroy this object, so it runs last, from a local copy.
    std::function<void(Outcome, const std::string&)> finished =
        std::move(self->callbacks_.finished);
    finished(outcome, message);
}

} // namespace vermilion::ui
