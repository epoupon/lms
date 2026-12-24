/*
 * Copyright (C) 2023 Emeric Poupon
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

#include "ScanStepRefreshMusicNNGenres.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <vector>

#include "core/ILogger.hpp"

#include "audio/Exception.hpp"
#include "audio/IMusicNNGenreClassifier.hpp"
#include "audio/MusicNNEmbeddings.hpp"
#include "database/IDb.hpp"
#include "database/ISession.hpp"
#include "database/objects/Genre.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/TrackMusicNNEmbeddings.hpp"
#include "database/objects/Types.hpp"

#include "ScanContext.hpp"
#include "ScannerSettings.hpp"

namespace lms::scanner
{
    namespace
    {
        constexpr std::size_t batchSize{ 100 };
        constexpr std::size_t maxGenreCountPerTrack{ 2 };

        // Scores are between 0 and 1, but the best one is rarely above 0.5
        std::optional<float> getMinScore(db::AudioAnalysisGenreMode mode)
        {
            switch (mode)
            {
            case db::AudioAnalysisGenreMode::Disabled:
                break;
            case db::AudioAnalysisGenreMode::Strict:
                return 0.4F;
            case db::AudioAnalysisGenreMode::Balanced:
                return 0.3F;
            case db::AudioAnalysisGenreMode::Permissive:
                return 0.2F;
            }

            return std::nullopt;
        }

        struct TrackGenres
        {
            db::TrackId trackId;
            std::vector<std::string_view> genres;
        };

        std::vector<std::string_view> findGenres(const audio::IMusicNNGenreClassifier& classifier, const db::TrackMusicNNEmbeddings& trackEmbeddings, float minScore)
        {
            // No data if no patch could be extracted
            if (trackEmbeddings.getData().empty())
                return {};

            audio::TrackMusicNNEmbeddings embeddings;
            audio::trackMusicNNEmbeddingsFromBlob(trackEmbeddings.getData(), embeddings);
            return classifier.findGenres(embeddings, minScore, maxGenreCountPerTrack);
        }

        bool hasGenres(db::ISession& session, db::TrackId trackId, std::span<const std::string_view> genres)
        {
            const std::vector<db::GenreId> currentGenreIds{ db::Genre::findIds(session, db::Genre::FindParameters{}.setTrack(trackId)) };
            if (currentGenreIds.size() != genres.size())
                return false;

            return std::ranges::all_of(genres, [&](std::string_view name) {
                const std::optional<db::Genre> genre{ db::Genre::findByFoldedName(session, name) };
                return genre && std::ranges::find(currentGenreIds, genre->getId()) != std::cend(currentGenreIds);
            });
        }

        // Genres whose tracks have changed are added to updatedGenreIds
        void setGenres(db::ISession& session, const TrackGenres& trackGenres, std::set<db::GenreId>& updatedGenreIds)
        {
            const std::vector<db::GenreId> previousGenreIds{ db::Genre::findIds(session, db::Genre::FindParameters{}.setTrack(trackGenres.trackId)) };
            updatedGenreIds.insert(std::cbegin(previousGenreIds), std::cend(previousGenreIds));

            std::vector<db::GenreId> genreIds;
            for (const std::string_view name : trackGenres.genres)
            {
                // Existing spelling is kept: it may come from the files
                std::optional<db::Genre> genre{ db::Genre::findByFoldedName(session, name) };
                if (!genre)
                    genre = db::Genre::create(session, name);

                genreIds.push_back(genre->getId());
            }
            updatedGenreIds.insert(std::cbegin(genreIds), std::cend(genreIds));

            db::Track::setGenres(session, trackGenres.trackId, genreIds);

            std::optional<db::Track> track{ db::Track::find(session, trackGenres.trackId) };
            track->setGenreSource(genreIds.empty() ? db::GenreSource::None : db::GenreSource::MusicNN);
            db::Track::update(session, *track);
        }

        // The steps that remove the orphaned genres and compute the genre stats have already been processed
        void updateGenres(db::ISession& session, const std::set<db::GenreId>& genreIds)
        {
            if (genreIds.empty())
                return;

            auto transaction{ session.createWriteTransaction() };

            for (const db::GenreId genreId : genreIds)
            {
                const std::size_t trackCount{ db::Genre::computeTrackCount(session, genreId) };
                if (trackCount == 0)
                {
                    db::Genre::destroy(session, std::array{ genreId });
                    continue;
                }

                std::optional<db::Genre> genre{ db::Genre::find(session, genreId) };
                genre->setTrackCount(trackCount);
                genre->setReleaseCount(db::Genre::computeReleaseCount(session, genreId));
                db::Genre::update(session, *genre);
            }
        }
    } // namespace

    bool ScanStepRefreshMusicNNGenres::needProcess([[maybe_unused]] const ScanContext& context) const
    {
        // fast enough when there is nothing to do
        return true;
    }

    void ScanStepRefreshMusicNNGenres::process(ScanContext& context)
    {
        if (const std::optional<float> minScore{ getMinScore(_settings.audioAnalysisGenreMode) })
            setMissingGenres(context, *minScore);
        else
            removeMusicNNGenres(context);
    }

    void ScanStepRefreshMusicNNGenres::setMissingGenres(ScanContext& context, float minScore)
    {
        std::unique_ptr<audio::IMusicNNGenreClassifier> classifier;
        try
        {
            classifier = audio::createMusicNNGenreClassifier(_settings.musicnnModelPath);
        }
        catch (const audio::Exception& e)
        {
            LMS_LOG(DBUPDATER, WARNING, "Cannot load MusicNN model, skipping genres: " << e.what());
            return;
        }

        db::ISession& session{ _db.getTLSSession() };

        // Tracks already processed are checked again, as their embeddings may have changed
        db::Track::FindParameters params;
        params.setGenreSources({ db::GenreSource::None, db::GenreSource::MusicNN });
        params.setHasMusicNNEmbeddings(true);

        {
            auto transaction{ session.createReadTransaction() };
            context.currentStepStats.totalElems = db::Track::getCount(session, params);
        }

        params.setSortMethod(db::TrackSortMethod::Id);
        params.setRange(db::Range{ .offset = 0, .size = batchSize });

        std::size_t updatedTrackCount{};
        std::set<db::GenreId> updatedGenreIds;
        while (!_abortScan)
        {
            std::vector<db::TrackId> trackIds;
            std::vector<TrackGenres> tracksToUpdate;
            try
            {
                auto transaction{ session.createReadTransaction() };

                trackIds = db::Track::findIds(session, params);
                for (const db::TrackId trackId : trackIds)
                {
                    TrackGenres trackGenres{ .trackId = trackId, .genres = findGenres(*classifier, *db::TrackMusicNNEmbeddings::find(session, trackId), minScore) };
                    if (!hasGenres(session, trackId, trackGenres.genres))
                        tracksToUpdate.push_back(std::move(trackGenres));
                }
            }
            catch (const audio::Exception& e)
            {
                LMS_LOG(DBUPDATER, WARNING, "Cannot compute MusicNN genres, skipping remaining tracks: " << e.what());
                break; // the genres already updated still have to be processed
            }

            if (trackIds.empty())
                break;
            params.setLastTrackId(trackIds.back());

            if (!tracksToUpdate.empty())
            {
                auto transaction{ session.createWriteTransaction() };
                for (const TrackGenres& trackGenres : tracksToUpdate)
                    setGenres(session, trackGenres, updatedGenreIds);
            }

            updatedTrackCount += tracksToUpdate.size();
            context.currentStepStats.processedElems += trackIds.size();
            _progressCallback(context.currentStepStats);
        }

        updateGenres(session, updatedGenreIds);
        LMS_LOG(DBUPDATER, DEBUG, "Updated MusicNN genres of " << updatedTrackCount << " tracks");
    }

    void ScanStepRefreshMusicNNGenres::removeMusicNNGenres(ScanContext& context)
    {
        db::ISession& session{ _db.getTLSSession() };

        db::Track::FindParameters params;
        params.setGenreSources({ db::GenreSource::MusicNN });

        {
            auto transaction{ session.createReadTransaction() };
            context.currentStepStats.totalElems = db::Track::getCount(session, params);
        }

        params.setRange(db::Range{ .offset = 0, .size = batchSize });

        std::set<db::GenreId> updatedGenreIds;
        while (!_abortScan)
        {
            auto transaction{ session.createWriteTransaction() };

            const std::vector<db::TrackId> trackIds{ db::Track::findIds(session, params) };
            if (trackIds.empty())
                break;

            for (const db::TrackId trackId : trackIds)
                setGenres(session, TrackGenres{ .trackId = trackId, .genres = {} }, updatedGenreIds);

            context.currentStepStats.processedElems += trackIds.size();
            _progressCallback(context.currentStepStats);
        }

        updateGenres(session, updatedGenreIds);
    }
} // namespace lms::scanner
