/*
 * Copyright (C) 2018 Emeric Poupon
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

#include "Explore.hpp"

#include <map>
#include <string>

#include <Wt/WApplication.h>
#include <Wt/WStackedWidget.h>

#include "ArtistView.hpp"
#include "FilteredLists.hpp"
#include "Filters.hpp"
#include "ReleaseView.hpp"
#include "SearchView.hpp"
#include "TrackListView.hpp"

namespace lms::ui
{
    namespace
    {
        void handleContentsPathChange(Wt::WStackedWidget* stack)
        {
            enum Idx
            {
                IdxFilteredLists = 0,
                IdxArtist,
                IdxRelease,
                IdxTrackList,
                IdxSearch,
            };

            static const std::map<std::string, int> indexes = {
                { "/artists", IdxFilteredLists },
                { "/releases", IdxFilteredLists },
                { "/tracks", IdxFilteredLists },
                { "/tracklists", IdxFilteredLists },
                { "/artist", IdxArtist },
                { "/release", IdxRelease },
                { "/tracklist", IdxTrackList },
                { "/search", IdxSearch },
            };

            for (const auto& index : indexes)
            {
                if (wApp->internalPathMatches(index.first))
                {
                    stack->setCurrentIndex(index.second);
                    return;
                }
            }
        }

    } // namespace

    Explore::Explore(std::unique_ptr<Filters> ownedFilters, PlayQueue& playQueue, SearchField& searchField)
        : Wt::WTemplate{ Wt::WString::tr("Lms.Explore.template") }
        , _playQueueController{ playQueue }
    {
        addFunction("tr", &Functions::tr);

        // Contents
        Wt::WStackedWidget* contentsStack{ bindNew<Wt::WStackedWidget>("contents") };
        contentsStack->setOverflow(Wt::Overflow::Visible); // wt makes it hidden by default

        Filters& filters{ *ownedFilters };

        // same order as enum Idx
        FilteredLists* filteredLists{ contentsStack->addNew<FilteredLists>(std::move(ownedFilters), _playQueueController) };
        contentsStack->addNew<Artist>(filters, _playQueueController);
        contentsStack->addNew<Release>(filters, _playQueueController);
        TrackList* trackList{ contentsStack->addNew<TrackList>(filters, _playQueueController) };
        trackList->trackListDeleted.connect(filteredLists, &FilteredLists::onTrackListDeleted);
        contentsStack->addNew<Search>(searchField, filters, _playQueueController);

        wApp->internalPathChanged().connect(this, [contentsStack] {
            handleContentsPathChange(contentsStack);
        });

        handleContentsPathChange(contentsStack);
    }
} // namespace lms::ui
