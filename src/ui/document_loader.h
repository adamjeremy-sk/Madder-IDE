// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Loads one file into a GtkSourceBuffer with exactly one encoding, from bytes already read or from
// its path, reporting progress and the end.

#pragma once

#include <gtksourceview/gtksource.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "core/text_format.h"
#include "ui/glib_timer.h"
#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

class DocumentLoader {
public:
    enum class Outcome {
        Loaded,
        LoadedWithInvalidBytes, // some bytes are shown as escapes; the document must not be saved
        Failed,
    };

    struct Callbacks {
        std::function<void(int)> progress; // percent loaded, only when it changes
        // Runs once; never after this object is gone. It may destroy this object.
        std::function<void(Outcome, const std::string&)> finished; // the error text when Failed
    };

    // Starts loading file (its location is set) into buffer. buffer and file must outlive this
    // object (borrowed). Destroying the object cancels the load; no callback runs afterwards.
    DocumentLoader(GtkSourceBuffer* buffer, GtkSourceFile* file, TextEncoding encoding,
                   Callbacks callbacks);

    // Starts loading `bytes`, the contents of file (its location is set), into buffer: they are
    // read from memory and the file is never opened, so the text is exactly these bytes (F1) and
    // nothing put in the file's place can hold the load up (F2). GtkSourceView clears the file's
    // location while it loads from memory; it is set again before `finished` runs. The progress is
    // the share of the bytes read so far, looked at every progress_ms. A null `bytes` loads as
    // empty. buffer and file must outlive this object (borrowed). Destroying the object cancels the
    // load; no callback runs afterwards. Tests pass a shorter progress_ms.
    DocumentLoader(GtkSourceBuffer* buffer, GtkSourceFile* file,
                   std::shared_ptr<const std::string> bytes, TextEncoding encoding,
                   Callbacks callbacks, unsigned progress_ms = kProgressMs);
    ~DocumentLoader();

    // How often the progress of a load from memory is looked at, in milliseconds.
    static constexpr unsigned kProgressMs = 100;

    DocumentLoader(const DocumentLoader&) = delete;
    DocumentLoader& operator=(const DocumentLoader&) = delete;

private:
    void start(TextEncoding encoding, GFileProgressCallback progress);
    void report(goffset current, goffset total);
    void tick();
    static void on_progress(goffset current, goffset total, gpointer ticket);
    static void on_loaded(GObject* source, GAsyncResult* result, gpointer ticket);

    Callbacks callbacks_;
    gtkx::ObjectPtr<GCancellable> cancellable_;
    gtkx::ObjectPtr<GtkSourceFileLoader> loader_;
    GtkSourceFile* file_ = nullptr;        // borrowed
    gtkx::ObjectPtr<GFile> location_;      // a load from memory: the file's location, set again
    gtkx::ObjectPtr<GInputStream> stream_; // a load from memory: the bytes, read by the loader
    std::uint64_t total_ = 0;              // a load from memory: the number of bytes
    unsigned progress_ms_ = kProgressMs;
    GlibTimer ticker_; // a load from memory: looks at the progress
    int percent_ = -1;
    gtkx::AsyncGuard<DocumentLoader> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
