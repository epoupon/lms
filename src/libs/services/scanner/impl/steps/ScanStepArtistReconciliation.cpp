/*
 * Copyright (C) 2024 Emeric Poupon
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

#include "ScanStepArtistReconciliation.hpp"

#include <algorithm>
#include <cassert>
#include <string>
#include <vector>

#include "core/ILogger.hpp"

#include "database/IDb.hpp"
#include "database/ISession.hpp"
#include "database/objects/Artist.hpp"
#include "database/objects/ArtistInfo.hpp"
#include "database/objects/Release.hpp"
#include "database/objects/ReleaseArtistLink.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/TrackArtistLink.hpp"
#include "database/objects/TrackList.hpp"

#include "ScanContext.hpp"
#include "ScannerSettings.hpp"
#include "helpers/ArtistHelpers.hpp"
#include "types/TrackMetadata.hpp"

namespace lms::scanner
{
    namespace
    {
        void recomputeArtist(db::ISession& session, db::TrackArtistLink link, db::AllowArtistMBIDFallback allowArtistMBIDFallback)
        {
            assert(!link.isArtistMBIDMatched());

            Artist artistInfo{ std::nullopt, link.getArtistName(), link.getArtistSortName().empty() ? std::nullopt : std::make_optional<std::string>(link.getArtistSortName()) };

            const db::Artist newArtist{ helpers::getOrCreateArtistByName(session, artistInfo, allowArtistMBIDFallback) };
            LMS_LOG(DB, DEBUG, "Reconcile artist link for track " << db::Track::find(session, link.getTrackId())->getAbsoluteFilePath() << ", type " << static_cast<int>(link.getType()) << " from artist " << link.getArtistId().toString() << " to " << newArtist.getId().toString());

            assert(newArtist.getId() != link.getArtistId());
            link.setArtist(newArtist.getId());
            db::TrackArtistLink::update(session, link);
        }

        void recomputeArtist(db::ISession& session, db::ReleaseArtistLink link, db::AllowArtistMBIDFallback allowArtistMBIDFallback)
        {
            assert(!link.isArtistMBIDMatched());

            Artist artistInfo{ std::nullopt, link.getArtistName(), link.getArtistSortName().empty() ? std::nullopt : std::make_optional<std::string>(link.getArtistSortName()) };

            const db::Artist newArtist{ helpers::getOrCreateArtistByName(session, artistInfo, allowArtistMBIDFallback) };
            LMS_LOG(DB, DEBUG, "Reconcile artist link for release '" << db::Release::find(session, link.getReleaseId())->getName() << "' from artist " << link.getArtistId().toString() << " to " << newArtist.getId().toString());

            assert(newArtist.getId() != link.getArtistId());
            link.setArtist(newArtist.getId());
            db::ReleaseArtistLink::update(session, link);
        }

        void recomputeArtist(db::ISession& session, db::ArtistInfo artistInfo, db::AllowArtistMBIDFallback allowArtistMBIDFallback)
        {
            assert(!artistInfo.isMBIDMatched());

            Artist artistMetadata{ std::nullopt, artistInfo.getName(), artistInfo.getSortName().empty() ? std::nullopt : std::make_optional<std::string>(artistInfo.getSortName()) };
            const db::Artist newArtist{ helpers::getOrCreateArtistByName(session, artistMetadata, allowArtistMBIDFallback) };
            LMS_LOG(DB, DEBUG, "Reconcile artist link for artist info " << artistInfo.getAbsoluteFilePath() << " from artist " << artistInfo.getArtistId().toString() << " to " << newArtist.getId().toString());

            assert(newArtist.getId() != artistInfo.getArtistId());
            artistInfo.setArtist(newArtist.getId());
            db::ArtistInfo::update(session, artistInfo);
        }
    } // namespace

    bool ScanStepArtistReconciliation::needProcess([[maybe_unused]] const ScanContext& context) const
    {
        // Since this step is very fast in case there is nothing to do, no need to skip if nothing has changed
        return true;
    }

    template<typename T>
    void ScanStepArtistReconciliation::reconcileArtistLinks(ScanContext& context)
    {
        static constexpr std::size_t batchSize{ 50 };

        const db::AllowArtistMBIDFallback allowArtistMBIDFallback{ _settings.allowArtistMBIDFallback };
        db::ISession& session{ _db.getTLSSession() };

        auto reconcileInBatches{ [&](const auto& findBatch) {
            std::vector<T> objects;
            while (!_abortScan)
            {
                objects.clear();
                {
                    auto transaction{ session.createReadTransaction() };
                    findBatch([&](const T& object) { objects.push_back(object); });
                }

                if (objects.empty())
                    break;

                {
                    auto transaction{ session.createWriteTransaction() };
                    for (const T& object : objects)
                    {
                        recomputeArtist(session, object, allowArtistMBIDFallback);
                        context.currentStepStats.processedElems++;
                    }

                    _progressCallback(context.currentStepStats);
                }
            }
        } };

        // Order is important
        reconcileInBatches([&](const auto& func) { T::findArtistNameNoLongerMatch(session, db::Range{ .offset = 0, .size = batchSize }, func); });
        reconcileInBatches([&](const auto& func) { T::findWithArtistNameAmbiguity(session, db::Range{ .offset = 0, .size = batchSize }, allowArtistMBIDFallback, func); });
    }

    void ScanStepArtistReconciliation::process(ScanContext& context)
    {
        // Relinking below relies on up to date artist names
        updateArtistNames(context);

        // Reconcile links and artist info when MBID not used to match
        reconcileArtistLinks<db::TrackArtistLink>(context);
        reconcileArtistLinks<db::ReleaseArtistLink>(context);
        reconcileArtistLinks<db::ArtistInfo>(context);

        // Relinking may have created artists or moved their sources
        updateArtistNames(context);
    }

    void ScanStepArtistReconciliation::updateArtistNames(ScanContext& context)
    {
        static constexpr std::size_t batchSize{ 50 };

        db::ISession& session{ _db.getTLSSession() };

        // The file scan only sets artist names/sort names on creation: this is the single place where they follow their sources
        struct ArtistToUpdate
        {
            std::optional<db::Artist> artist;
            std::string name;
            std::string sortName;
        };
        std::vector<ArtistToUpdate> artistsToUpdate;
        {
            auto transaction{ session.createReadTransaction() };

            db::Artist::findNameUpdates(session, [&](const db::Artist& artist, std::string_view newName, std::string_view newSortName) {
                artistsToUpdate.push_back(ArtistToUpdate{ .artist = artist, .name = std::string{ newName }, .sortName = std::string{ newSortName } });
            });
        }

        std::size_t index{};
        while (index < artistsToUpdate.size() && !_abortScan)
        {
            auto transaction{ session.createWriteTransaction() };

            for (const std::size_t batchEnd{ std::min(index + batchSize, artistsToUpdate.size()) }; index < batchEnd; ++index)
            {
                ArtistToUpdate& artistToUpdate{ artistsToUpdate[index] };
                LMS_LOG(DBUPDATER, DEBUG, "Updating artist " << artistToUpdate.artist->getId().toString() << " name to '" << artistToUpdate.name << "', sort name to '" << artistToUpdate.sortName << "'");
                artistToUpdate.artist->setName(artistToUpdate.name);
                artistToUpdate.artist->setSortName(artistToUpdate.sortName);
                db::Artist::update(session, *artistToUpdate.artist);
            }
        }

        _progressCallback(context.currentStepStats);
    }
} // namespace lms::scanner
