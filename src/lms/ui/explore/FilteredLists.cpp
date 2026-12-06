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

#include "FilteredLists.hpp"

#include <array>
#include <string_view>

#include <Wt/WStackedWidget.h>

#include "ArtistsView.hpp"
#include "Filters.hpp"
#include "LmsApplication.hpp"
#include "ModalManager.hpp"
#include "ReleasesView.hpp"
#include "TrackListsView.hpp"
#include "TracksView.hpp"

namespace lms::ui
{
    namespace
    {
        // same order as the stack
        constexpr std::array<std::string_view, 4> listPaths{ "/artists", "/releases", "/tracks", "/tracklists" };
    } // namespace

    FilteredLists::FilteredLists(std::unique_ptr<Filters> filters, PlayQueueController& playQueueController)
        : Wt::WTemplate{ Wt::WString::tr("Lms.Explore.template.filtered-lists") }
    {
        _filters = bindWidget("filters", std::move(filters));

        _stack = bindNew<Wt::WStackedWidget>("lists");
        _stack->setOverflow(Wt::Overflow::Visible); // wt makes it hidden by default

        _stack->addNew<Artists>(*_filters);
        _stack->addNew<Releases>(*_filters, playQueueController);
        _stack->addNew<Tracks>(*_filters, playQueueController);
        _trackLists = _stack->addNew<TrackLists>(*_filters);

        _filters->selected().connect(this, [this] {
            // The value may come from a dialog (track info): it would hide the list we go to
            LmsApp->getModalManager().disposeAll();
            LmsApp->setInternalPath(_lastListPath, true);
        });

        LmsApp->internalPathChanged().connect(this, [this] {
            handlePathChange();
        });

        handlePathChange();
    }

    void FilteredLists::onTrackListDeleted(db::TrackListId trackListId)
    {
        _trackLists->onTrackListDeleted(trackListId);
    }

    void FilteredLists::handlePathChange()
    {
        for (std::size_t i{}; i < listPaths.size(); ++i)
        {
            const std::string path{ listPaths[i] };
            if (LmsApp->internalPathMatches(path))
            {
                _stack->setCurrentIndex(static_cast<int>(i));
                _lastListPath = path;
                return;
            }
        }
    }
} // namespace lms::ui
