// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellPool: idle dictionaries lent out under a mutex and given back by their leases.

#include "ui/spell_pool.h"

#include <utility>

namespace vermilion::ui {

SpellPool::Lease::Lease(std::shared_ptr<SpellPool> pool,
                        std::unique_ptr<SpellDictionary> dictionary)
    : pool_(std::move(pool)), dictionary_(std::move(dictionary)) {}

SpellPool::Lease& SpellPool::Lease::operator=(Lease&& other) noexcept {
    if (this != &other) {
        give_back();
        pool_ = std::move(other.pool_);
        dictionary_ = std::move(other.dictionary_);
    }
    return *this;
}

SpellPool::Lease::~Lease() {
    give_back();
}

void SpellPool::Lease::give_back() {
    if (pool_ != nullptr && dictionary_ != nullptr) {
        pool_->give_back(std::move(dictionary_));
    }
    pool_.reset();
    dictionary_.reset();
}

SpellPool::Lease SpellPool::take(const std::string& tag) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = idle_.begin(); it != idle_.end(); ++it) {
            if ((*it)->tag() == tag) {
                std::unique_ptr<SpellDictionary> found = std::move(*it);
                idle_.erase(it);
                return Lease(shared_from_this(), std::move(found));
            }
        }
    }
    std::unique_ptr<SpellDictionary> opened = SpellDictionary::open(tag); // outside the lock
    if (opened == nullptr) {
        return Lease();
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++opened_;
    }
    return Lease(shared_from_this(), std::move(opened));
}

std::size_t SpellPool::idle() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return idle_.size();
}

std::size_t SpellPool::opened() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return opened_;
}

void SpellPool::give_back(std::unique_ptr<SpellDictionary> dictionary) {
    std::lock_guard<std::mutex> lock(mutex_);
    idle_.push_back(std::move(dictionary));
}

} // namespace vermilion::ui
