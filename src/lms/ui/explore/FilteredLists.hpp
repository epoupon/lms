/*
 * Copyright (C) 2026 Emeric Poupon
 *
 * This file is part of LMS.
 *
 * LMS is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LMS is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with LMS.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <memory>
#include <string>

#include <Wt/WTemplate.h>

#include "database/objects/TrackListId.hpp"

namespace Wt
{
    class WStackedWidget;
}

namespace lms::ui
{
    class Filters;
    class PlayQueueController;
    class TrackLists;

    // The lists narrowed by the filters (artists, releases, tracks and playlists), below the filters they share
    class FilteredLists : public Wt::WTemplate
    {
    public:
        FilteredLists(std::unique_ptr<Filters> filters, PlayQueueController& playQueueController);

        void onTrackListDeleted(db::TrackListId trackListId);

    private:
        void handlePathChange();

        Filters* _filters{};
        Wt::WStackedWidget* _stack{};
        TrackLists* _trackLists{};
        std::string _lastListPath{ "/releases" }; // where a selected filter value leads
    };
} // namespace lms::ui
