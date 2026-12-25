// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fixture of the tests of the choices after a merge: the comparison of the document with its
// file as the diff window makes it, without the window.

#pragma once

#include <memory>
#include <optional>
#include <string>

#include "core/diff_disk.h"
#include "core/diff_job.h"
#include "merge_test_util.h"
#include "ui/compare_target.h"

namespace merge_test {

using vermilion::DiffChange;
using vermilion::DiffChoice;
using vermilion::DiffReport;
using vermilion::kNoPlace;

class MergeChoiceTest : public MergeTest {
protected:
    void SetUp() override {
        MergeTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        target_ = std::make_shared<vermilion::ui::CompareTarget>(
            *tabs_, id_, nullptr, [this](DocumentId id) { external_->places_changed(id); });
        target_->join(request_, std::string(), std::nullopt);
    }

    // What Show diff or Refresh shows.
    const DiffReport& compare() {
        vermilion::DiffRequest sides =
            vermilion::disk_request(path_, *list_.find(id_), text(), 1000000);
        target_->taken(sides, true);
        compared_ = vermilion::read_sides(sides, {});
        report_ = vermilion::compare_sides(compared_, {});
        return report_;
    }

    // What the window does with a choice for change `index` of the report.
    bool choose(std::size_t index, DiffChoice choice) {
        vermilion::ui::DiffLauncher::Made made;
        made.change = report_.layout.changes.at(index);
        made.choice = choice;
        made.places_hold = vermilion::places_hold(compared_);
        if (choice != DiffChoice::KeepMine) {
            made.edit = vermilion::choice_edit(compared_.left.side.text, compared_.right.side.text,
                                               made.change, choice);
        }
        const bool done = request_.target.choose(made);
        settle();
        return done;
    }

    bool take_back() {
        const bool done = request_.target.take_back();
        settle();
        return done;
    }

    // The look that follows a choice has ended, and the bar is as it says.
    void settle() {
        EXPECT_TRUE(pump_until([this] { return !external_->busy() && !page()->busy(); }));
    }

    std::string bar() const { return page()->banner_visible() ? page()->banner_text() : ""; }

    std::shared_ptr<vermilion::ui::CompareTarget> target_;
    vermilion::ui::DiffLauncher::Request request_;
    vermilion::DiffSnapshot compared_;
    DiffReport report_;
};

} // namespace merge_test
