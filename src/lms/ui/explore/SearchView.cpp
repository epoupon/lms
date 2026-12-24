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

#include "SearchView.hpp"

#include <algorithm>
#include <array>
#include <span>

#include <Wt/WAnchor.h>
#include <Wt/WContainerWidget.h>
#include <Wt/WStackedWidget.h>

#include "database/ISession.hpp"
#include "database/objects/Artist.hpp"
#include "database/objects/Release.hpp"
#include "database/objects/Track.hpp"

#include "LmsApplication.hpp"
#include "Utils.hpp"
#include "common/InfiniteScrollingContainer.hpp"
#include "common/SearchField.hpp"
#include "explore/ArtistListHelpers.hpp"
#include "explore/ReleaseHelpers.hpp"
#include "explore/TrackListHelpers.hpp"

namespace lms::ui
{
    namespace
    {
        // same order as the stack: the overview, then each type alone
        constexpr std::array<std::string_view, 4> paths{ "/search", "/search/releases", "/search/artists", "/search/tracks" };

        std::unique_ptr<Wt::WAnchor> createAnchor(std::string_view path)
        {
            return std::make_unique<Wt::WAnchor>(Wt::WLink{ Wt::LinkType::InternalPath, std::string{ path } });
        }

        InfiniteScrollingContainer* addAllResultsPage(Wt::WStackedWidget& stack, const Wt::WString& name, const Wt::WString& containerText)
        {
            Wt::WTemplate* page{ stack.addNew<Wt::WTemplate>(Wt::WString::tr("Lms.Explore.Search.template.all")) };
            Wt::WAnchor* allResults{ page->bindWidget("all-results", createAnchor(paths[0])) };
            allResults->setTextFormat(Wt::TextFormat::XHTML);
            allResults->setText(Wt::WString::tr("Lms.Explore.Search.template.all-results").arg(Wt::WString::tr("Lms.Explore.Search.all-results")));
            page->bindString("name", name);

            InfiniteScrollingContainer* container{ page->bindNew<InfiniteScrollingContainer>("results", containerText) };
            container->setNoResultsMessage(Wt::WString::tr("Lms.Explore.no-results"));
            return container;
        }

        std::string toDisplayedCount(std::size_t count, std::size_t maxDisplayedCount)
        {
            return count > maxDisplayedCount ? std::to_string(maxDisplayedCount) + "+" : std::to_string(count);
        }

        std::unique_ptr<Wt::WTemplate> createShowAllEntry(const Wt::WAnchor& showAll)
        {
            auto entry{ std::make_unique<Wt::WTemplate>(Wt::WString::tr("Lms.Explore.Search.template.show-all-entry")) };
            entry->bindNew<Wt::WAnchor>("show-all", showAll.link(), showAll.text());
            return entry;
        }
    } // namespace

    Search::Search(SearchField& searchField, Filters& filters, PlayQueueController& playQueueController)
        : Wt::WTemplate{ Wt::WString::tr("Lms.Explore.Search.template") }
        , _filters{ filters }
        , _playQueueController{ playQueueController }
        , _searchField{ searchField }
    {
        _searchField.searchChanged.connect(this, [this] {
            const bool isSearchShown{ LmsApp->internalPathMatches(std::string{ paths[0] }) };

            // Spaces only away from the search: nothing to show, and the last search stays for Back
            if (!isSearchShown && utils::splitSearchKeywords(_searchField.text().toUTF8()).empty())
                return;

            refreshView();
            // Also from the page of a single type: the new search may only match the other types
            if (!isSearchShown || _stack->currentIndex() != 0)
                LmsApp->setInternalPath(std::string{ paths[0] }, true);
        });

        _stack = bindNew<Wt::WStackedWidget>("contents");
        _stack->setOverflow(Wt::Overflow::Visible); // wt makes it hidden by default

        Wt::WTemplate* overview{ _stack->addNew<Wt::WTemplate>(Wt::WString::tr("Lms.Explore.Search.template.overview")) };
        const auto addSection{ [&](const std::string& varName, const char* templateKey, std::string_view showAllPath, std::size_t previewCount) {
            Section section;
            section.previewCount = previewCount;
            section.section = overview->bindNew<Wt::WTemplate>(varName, Wt::WString::tr(templateKey));
            section.section->addFunction("tr", &Wt::WTemplate::Functions::tr);
            section.section->setHidden(true);
            section.showAll = section.section->bindWidget("show-all", createAnchor(showAllPath));
            section.preview = section.section->bindNew<Wt::WContainerWidget>("preview");
            return section;
        } };
        _releasesSection = addSection("releases", "Lms.Explore.Search.template.releases-section", paths[1], _rowPreviewCount);
        _artistsSection = addSection("artists", "Lms.Explore.Search.template.artists-section", paths[2], _rowPreviewCount);
        _tracksSection = addSection("tracks", "Lms.Explore.Search.template.tracks-section", paths[3], _trackPreviewCount);
        utils::bindScrollButtons(*_releasesSection.section, "scroll-buttons", *_releasesSection.preview);
        utils::bindScrollButtons(*_artistsSection.section, "scroll-buttons", *_artistsSection.preview);
        _noResults = overview->bindNew<Wt::WTemplate>("no-results", Wt::WString::tr("Lms.Explore.Search.template.no-results"));
        _noResults->addFunction("tr", &Wt::WTemplate::Functions::tr);
        _noResults->setHidden(true);

        // same order as paths
        _releases = addAllResultsPage(*_stack, Wt::WString::tr("Lms.Explore.releases"), Wt::WString::tr("Lms.Explore.Releases.template.container"));
        _artists = addAllResultsPage(*_stack, Wt::WString::tr("Lms.Explore.artists"), Wt::WString::tr("Lms.Explore.Artists.template.container"));
        _tracks = addAllResultsPage(*_stack, Wt::WString::tr("Lms.Explore.tracks"), Wt::WString::tr("Lms.Explore.Tracks.template.entry-container"));
        _releases->onRequestElements.connect(this, [this] { addSomeReleases(); });
        _artists->onRequestElements.connect(this, [this] { addSomeArtists(); });
        _tracks->onRequestElements.connect(this, [this] { addSomeTracks(); });

        LmsApp->internalPathChanged().connect(this, [this] { handlePathChange(); });
        handlePathChange();
    }

    void Search::handlePathChange()
    {
        if (!LmsApp->internalPathMatches(std::string{ paths[0] }))
        {
            if (_isShown)
                _searchField.setText({});
            _isShown = false;
            return;
        }

        // The overview for "/search" and for unknown sub paths
        int index{};
        for (std::size_t i{ 1 }; i < paths.size(); ++i)
        {
            if (LmsApp->internalPathMatches(std::string{ paths[i] }))
                index = static_cast<int>(i);
        }
        _stack->setCurrentIndex(index);

        // Not when typing in it: setting the same text would disturb what is being typed
        const Wt::WString searchText{ Wt::WString::fromUTF8(_searchText) };
        if (_searchField.text() != searchText)
            _searchField.setText(searchText);
        _isShown = true;
    }

    void Search::refreshView()
    {
        _searchText = _searchField.text().toUTF8();
        _keywords = utils::splitSearchKeywords(_searchText);

        // One more than displayed, to tell there are more
        const db::Range countRange{ 0, _maxDisplayedCount + 1 };
        const auto updateSection{ [](Section& section, std::size_t count) {
            section.section->setHidden(count == 0);
            section.showAll->setHidden(count <= section.previewCount);
            section.showAll->setText(Wt::WString::tr("Lms.Explore.Search.show-all").arg(toDisplayedCount(count, _maxDisplayedCount)));
        } };

        _releasesSection.preview->clear();
        _artistsSection.preview->clear();
        _tracksSection.preview->clear();

        std::size_t totalCount{};
        if (!_keywords.empty())
        {
            db::ISession& session{ LmsApp->getDbSession() };
            auto transaction{ session.createReadTransaction() };

            {
                db::Release::FindParameters params;
                params.setKeywords(_keywords);
                params.setSortMethod(db::ReleaseSortMethod::KeywordRelevance);
                params.setRange(countRange);
                const std::vector<db::ReleaseId> ids{ db::Release::findIds(session, params) };
                for (const db::ReleaseId id : std::span{ ids }.first(std::min(ids.size(), _releasesSection.previewCount)))
                {
                    if (const auto release{ db::Release::find(session, id) })
                        _releasesSection.preview->addWidget(releaseListHelpers::createEntry(*release, { releaseListHelpers::DisplayOptions::ShowArtist }));
                }
                updateSection(_releasesSection, ids.size());
                if (ids.size() > _releasesSection.previewCount)
                    _releasesSection.preview->addWidget(createShowAllEntry(*_releasesSection.showAll));
                totalCount += ids.size();
            }

            {
                db::Artist::FindParameters params;
                params.setKeywords(_keywords);
                params.setSortMethod(db::ArtistSortMethod::KeywordRelevance);
                params.setRange(countRange);
                const std::vector<db::ArtistId> ids{ db::Artist::findIds(session, params) };
                for (const db::ArtistId id : std::span{ ids }.first(std::min(ids.size(), _artistsSection.previewCount)))
                {
                    if (const auto artist{ db::Artist::find(session, id) })
                        _artistsSection.preview->addWidget(artistListHelpers::createEntry(*artist));
                }
                updateSection(_artistsSection, ids.size());
                if (ids.size() > _artistsSection.previewCount)
                    _artistsSection.preview->addWidget(createShowAllEntry(*_artistsSection.showAll));
                totalCount += ids.size();
            }

            {
                db::Track::FindParameters params;
                params.setKeywords(_keywords);
                params.setSortMethod(db::TrackSortMethod::KeywordRelevance);
                params.setRange(countRange);
                const std::vector<db::TrackId> ids{ db::Track::findIds(session, params) };
                for (const db::TrackId id : std::span{ ids }.first(std::min(ids.size(), _tracksSection.previewCount)))
                {
                    if (const auto track{ db::Track::find(session, id) })
                        _tracksSection.preview->addWidget(trackListHelpers::createEntry(*track, _playQueueController, _filters));
                }
                updateSection(_tracksSection, ids.size());
                totalCount += ids.size();
            }
        }
        else
        {
            updateSection(_releasesSection, 0);
            updateSection(_artistsSection, 0);
            updateSection(_tracksSection, 0);
        }
        _noResults->setHidden(_keywords.empty() || totalCount > 0);

        _releases->reset();
        _artists->reset();
        _tracks->reset();
    }

    void Search::addSomeReleases()
    {
        std::size_t count{};
        if (!_keywords.empty())
        {
            db::ISession& session{ LmsApp->getDbSession() };
            auto transaction{ session.createReadTransaction() };

            db::Release::FindParameters params;
            params.setKeywords(_keywords);
            params.setSortMethod(db::ReleaseSortMethod::KeywordRelevance);
            params.setRange(db::Range{ _releases->getCount(), _batchSize });
            db::Release::find(session, params, [&](const db::Release& release) {
                _releases->add(releaseListHelpers::createEntry(release, { releaseListHelpers::DisplayOptions::ShowArtist }));
                ++count;
            });
        }
        _releases->setHasMore(count == _batchSize);
    }

    void Search::addSomeArtists()
    {
        std::size_t count{};
        if (!_keywords.empty())
        {
            db::ISession& session{ LmsApp->getDbSession() };
            auto transaction{ session.createReadTransaction() };

            db::Artist::FindParameters params;
            params.setKeywords(_keywords);
            params.setSortMethod(db::ArtistSortMethod::KeywordRelevance);
            params.setRange(db::Range{ _artists->getCount(), _batchSize });
            db::Artist::find(session, params, [&](const db::Artist& artist) {
                _artists->add(artistListHelpers::createEntry(artist));
                ++count;
            });
        }
        _artists->setHasMore(count == _batchSize);
    }

    void Search::addSomeTracks()
    {
        std::size_t count{};
        if (!_keywords.empty())
        {
            db::ISession& session{ LmsApp->getDbSession() };
            auto transaction{ session.createReadTransaction() };

            db::Track::FindParameters params;
            params.setKeywords(_keywords);
            params.setSortMethod(db::TrackSortMethod::KeywordRelevance);
            params.setRange(db::Range{ _tracks->getCount(), _batchSize });
            db::Track::find(session, params, [&](const db::Track& track) {
                _tracks->add(trackListHelpers::createEntry(track, _playQueueController, _filters));
                ++count;
            });
        }
        _tracks->setHasMore(count == _batchSize);
    }
} // namespace lms::ui
