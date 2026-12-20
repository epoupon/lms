/*
 * Copyright (C) 2025 Emeric Poupon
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

#include "database/objects/Genre.hpp"

#include <Wt/Dbo/Impl.h>

#include "core/ILogger.hpp"
#include "core/String.hpp"
#include "core/Utils.hpp"

#include "ArtistDbo.hpp"
#include "ArtworkDbo.hpp"
#include "ClusterDbo.hpp"
#include "DboAccess.hpp"
#include "DirectoryDbo.hpp"
#include "GenreDbo.hpp"
#include "GroupingDbo.hpp"
#include "LanguageDbo.hpp"
#include "MediaLibraryDbo.hpp"
#include "MediumDbo.hpp"
#include "MoodDbo.hpp"
#include "MovementDbo.hpp"
#include "ReleaseDbo.hpp"
#include "Session.hpp"
#include "TrackArtistLinkDbo.hpp"
#include "TrackDbo.hpp"
#include "TrackEmbeddedImageDbo.hpp"
#include "TrackEmbeddedImageLinkDbo.hpp"
#include "TrackLyricsDbo.hpp"
#include "Utils.hpp"
#include "WorkDbo.hpp"
#include "traits/IdTypeTraits.hpp"
#include "traits/StringViewTraits.hpp"

LMS_DB_INSTANTIATE_OBJECT(lms::db::Genre)

namespace lms::db
{
    namespace
    {
        template<typename ResultType>
        Wt::Dbo::Query<ResultType> createQuery(ISession& session, std::string_view itemToSelect, const Genre::FindParameters& params)
        {
            checkReadTransaction(session);

            auto query{ getDboSession(session)->query<ResultType>("SELECT " + std::string{ itemToSelect } + " FROM genre g") };

            const bool joinTracks{ params.artist.isValid() || params.track.isValid() || params.release.isValid()
                                   || params.sortMethod == GenreSortMethod::TrackCountDesc };
            if (joinTracks)
                query.join("track_genre t_g ON t_g.genre_id = g.id");

            if (params.track.isValid())
                query.where("t_g.track_id = ?").bind(params.track);

            if (params.release.isValid())
            {
                query.join("track t ON t.id = t_g.track_id");
                query.where("t.release_id = ?").bind(params.release);
            }

            // An artist can be linked several times to a track (once per link type): a membership test does not duplicate the tracks
            if (params.artist.isValid())
                query.where("t_g.track_id IN (SELECT t_a_l.track_id FROM track_artist_link t_a_l WHERE t_a_l.artist_id = ?)").bind(params.artist);

            switch (params.sortMethod)
            {
            case GenreSortMethod::None:
                break;
            case GenreSortMethod::Name:
                query.orderBy("g.folded_name, g.id");
                break;
            case GenreSortMethod::TrackCountDesc:
                query.orderBy("COUNT(t_g.track_id) DESC");
                break;
            }

            // Only the track_genre join duplicates genres, and not when filtering by track: track_genre has a UNIQUE constraint on (track_id, genre_id)
            if (joinTracks && !params.track.isValid())
                query.groupBy("g.id");

            return query;
        }

        template<typename ResultType>
        Wt::Dbo::Query<ResultType> createQuery(ISession& session, const Genre::FindParameters& params)
        {
            std::string_view itemToSelect;

            if constexpr (std::is_same_v<ResultType, GenreId>)
                itemToSelect = "g.id";
            else if constexpr (std::is_same_v<ResultType, Wt::Dbo::ptr<dbo::Genre>>)
                itemToSelect = "g";
            else
                static_assert(core::utils::dependent_false_v<ResultType>, "Unhandled type");

            return createQuery<ResultType>(session, itemToSelect, params);
        }
    } // namespace

    Genre::Genre(std::string_view name)
    {
        setName(name);
    }

    void Genre::setName(std::string_view name)
    {
        _name = core::stringUtils::utf8Truncate(name, maxNameLength);
        LMS_LOG_IF(DB, WARNING, name.size() > maxNameLength, "Genre name too long, truncated to '" << _name << "'");
    }

    void dbo::Genre::updateFoldedNames()
    {
        _foldedName = core::stringUtils::foldForComparison(_name);
    }

    Genre Genre::create(ISession& session, std::string_view name)
    {
        return utils::addObject(session, std::unique_ptr<dbo::Genre>{ new dbo::Genre{ name } });
    }

    void Genre::destroy(ISession& session, std::span<const GenreId> ids)
    {
        utils::destroyObjects<dbo::Genre>(session, ids);
    }

    std::size_t Genre::getCount(ISession& session)
    {
        checkReadTransaction(session);
        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(*) FROM genre"));
    }

    std::vector<GenreId> Genre::findIds(ISession& session, const FindParameters& params)
    {
        checkReadTransaction(session);
        auto query{ createQuery<GenreId>(session, params) };
        return utils::execRangeQuery<GenreId>(query, params.range);
    }

    std::vector<Genre> Genre::find(ISession& session, const FindParameters& params)
    {
        checkReadTransaction(session);
        auto query{ createQuery<Wt::Dbo::ptr<dbo::Genre>>(session, params) };
        return utils::execRangeObjectQuery(query, params.range);
    }

    void Genre::find(ISession& session, const FindParameters& params, const std::function<void(const Genre&)>& func)
    {
        checkReadTransaction(session);
        auto query{ createQuery<Wt::Dbo::ptr<dbo::Genre>>(session, params) };
        utils::forEachQueryRangeObject(query, params.range, func);
    }

    std::optional<Genre> Genre::find(ISession& session, GenreId id)
    {
        checkReadTransaction(session);

        if (!id.isValid())
            return std::nullopt;

        return utils::fetchQuerySingleObject(getDboSession(session)->find<dbo::Genre>().where("id = ?").bind(id));
    }

    std::optional<Genre> Genre::findByFoldedName(ISession& session, std::string_view name)
    {
        checkReadTransaction(session);

        name = core::stringUtils::utf8Truncate(name, maxNameLength);

        return utils::fetchQuerySingleObject(getDboSession(session)->find<dbo::Genre>().where("folded_name = ?").bind(core::stringUtils::foldForComparison(name)));
    }

    void Genre::update(ISession& session, const Genre& genre)
    {
        utils::updateObject<dbo::Genre>(session, genre);
    }

    std::vector<GenreId> Genre::findOrphanIds(ISession& session, std::optional<Range> range)
    {
        checkReadTransaction(session);
        auto query{ getDboSession(session)->query<GenreId>("SELECT g.id FROM genre g WHERE NOT EXISTS (SELECT 1 FROM track_genre t_g WHERE t_g.genre_id = g.id)") };
        return utils::execRangeQuery<GenreId>(query, range);
    }

    std::size_t Genre::computeTrackCount(ISession& session, GenreId id)
    {
        checkReadTransaction(session);
        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(t.id) FROM track t INNER JOIN track_genre t_g ON t_g.track_id = t.id").where("t_g.genre_id = ?").bind(id));
    }

    std::size_t Genre::computeReleaseCount(ISession& session, GenreId id)
    {
        checkReadTransaction(session);
        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(DISTINCT t.release_id) FROM track t INNER JOIN track_genre t_g ON t_g.track_id = t.id").where("t_g.genre_id = ?").bind(id));
    }

} // namespace lms::db
