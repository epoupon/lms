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

#include <string>
#include <string_view>
#include <vector>

#include <Wt/WTemplate.h>

namespace Wt
{
    class WAnchor;
    class WContainerWidget;
    class WStackedWidget;
} // namespace Wt

namespace lms::ui
{
    class Filters;
    class InfiniteScrollingContainer;
    class PlayQueueController;
    class SearchField;

    // Searches the whole library for what is typed in searchField, by name: filters don't apply
    // An overview shows the first results of each type, and each type can be shown alone ("Show all")
    // searchField shows the search only on this view: it is emptied when leaving it, and filled again when coming back
    class Search : public Wt::WTemplate
    {
    public:
        Search(SearchField& searchField, Filters& filters, PlayQueueController& playQueueController);

    private:
        struct Section
        {
            Wt::WTemplate* section{};
            Wt::WAnchor* showAll{};
            Wt::WContainerWidget* preview{};
            std::size_t previewCount{};
        };

        void handlePathChange();
        void refreshView();

        void addSomeReleases();
        void addSomeArtists();
        void addSomeTracks();

        static constexpr std::size_t _rowPreviewCount{ 12 }; // albums and artists, in a row that scrolls sideways
        static constexpr std::size_t _trackPreviewCount{ 6 };
        static constexpr std::size_t _batchSize{ 30 };
        static constexpr std::size_t _maxDisplayedCount{ 100 };

        Filters& _filters;
        PlayQueueController& _playQueueController;
        SearchField& _searchField;
        Wt::WStackedWidget* _stack{};
        bool _isShown{};

        Section _releasesSection;
        Section _artistsSection;
        Section _tracksSection;
        Wt::WTemplate* _noResults{};

        InfiniteScrollingContainer* _releases{};
        InfiniteScrollingContainer* _artists{};
        InfiniteScrollingContainer* _tracks{};

        std::string _searchText;
        std::vector<std::string_view> _keywords;
    };
} // namespace lms::ui
