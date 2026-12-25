// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Enchant dictionaries that spell checking shares between the main thread and its worker jobs,
// each lent to one thread at a time.

#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "ui/spell_dictionary.h"

namespace vermilion::ui {

// Enchant is not thread-safe, and a dictionary takes tens of milliseconds to load: so the
// dictionaries are kept here and lent out, one to each thread that needs one, and never to two
// threads at once. A job on a worker thread takes a dictionary for its piece and gives it back at
// the end; the next job, on whatever thread, takes it again. Shared (std::shared_ptr) by the
// checker and every lease, so a job that outlives the checker still gives its dictionary back.
// Every function may be called from any thread.
class SpellPool : public std::enable_shared_from_this<SpellPool> {
public:
    // One dictionary lent to the caller's thread; it goes back to the pool when the lease is
    // destroyed. Move-only. Empty when Enchant has no dictionary for the tag.
    class Lease {
    public:
        Lease() = default;
        Lease(Lease&& other) noexcept = default;
        Lease& operator=(Lease&& other) noexcept;
        ~Lease();

        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;

        SpellDictionary* get() const { return dictionary_.get(); }
        SpellDictionary* operator->() const { return dictionary_.get(); }
        explicit operator bool() const { return dictionary_ != nullptr; }

    private:
        friend class SpellPool;
        Lease(std::shared_ptr<SpellPool> pool, std::unique_ptr<SpellDictionary> dictionary);
        void give_back();

        std::shared_ptr<SpellPool> pool_;
        std::unique_ptr<SpellDictionary> dictionary_;
    };

    // A dictionary of `tag` that no other thread holds: an idle one, or one opened now (on the
    // caller's thread, tens of milliseconds) when none is idle.
    Lease take(const std::string& tag);

    // How many dictionaries are idle now, and how many were opened in all (for the tests).
    std::size_t idle() const;
    std::size_t opened() const;

private:
    void give_back(std::unique_ptr<SpellDictionary> dictionary);

    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<SpellDictionary>> idle_; // guarded by mutex_
    std::size_t opened_ = 0;                             // guarded by mutex_
};

} // namespace vermilion::ui
