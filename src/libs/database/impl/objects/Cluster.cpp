/*
 * Copyright (C) 2013-2016 Emeric Poupon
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

#include "database/objects/Cluster.hpp"

#include <Wt/Dbo/Impl.h>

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

LMS_DB_INSTANTIATE_OBJECT(lms::db::Cluster)
LMS_DB_INSTANTIATE_OBJECT(lms::db::ClusterType)

namespace lms::db
{
    namespace
    {
        template<typename ResultType>
        Wt::Dbo::Query<ResultType> createQuery(ISession& session, std::string_view itemToSelect, const Cluster::FindParameters& params)
        {
            checkReadTransaction(session);

            auto query{ getDboSession(session)->query<ResultType>("SELECT " + std::string{ itemToSelect } + " FROM cluster c") };

            const bool joinTracks{ params.track.isValid() || params.release.isValid() || params.artist.isValid() || params.trackList.isValid()
                                   || params.sortMethod == ClusterSortMethod::TrackCountDesc };
            if (joinTracks)
                query.join("track_cluster t_c ON t_c.cluster_id = c.id");

            if (!params.clusterTypeName.empty())
                query.join("cluster_type c_t ON c_t.id = c.cluster_type_id");

            if (params.track.isValid())
                query.where("t_c.track_id = ?").bind(params.track);

            if (params.release.isValid())
            {
                query.join("track t ON t.id = t_c.track_id");
                query.where("t.release_id = ?").bind(params.release);
            }

            // An artist can be linked several times to a track (once per link type), and a track can be several times in a track list:
            // membership tests do not duplicate the tracks
            if (params.artist.isValid())
                query.where("t_c.track_id IN (SELECT t_a_l.track_id FROM track_artist_link t_a_l WHERE t_a_l.artist_id = ?)").bind(params.artist);

            if (params.trackList.isValid())
                query.where("t_c.track_id IN (SELECT t_l_e.track_id FROM tracklist_entry t_l_e WHERE t_l_e.tracklist_id = ?)").bind(params.trackList);

            assert(!params.clusterType.isValid() || params.clusterTypeName.empty());
            if (params.clusterType.isValid())
                query.where("c.cluster_type_id = ?").bind(params.clusterType);
            else if (!params.clusterTypeName.empty())
                query.where("c_t.name = ?").bind(params.clusterTypeName);

            switch (params.sortMethod)
            {
            case ClusterSortMethod::None:
                break;
            case ClusterSortMethod::Name:
                query.orderBy("c.folded_name, c.id");
                break;
            case ClusterSortMethod::TrackCountDesc:
                query.orderBy("COUNT(*) DESC");
                break;
            }

            // Only the track_cluster join duplicates clusters, and not when filtering by track: track_cluster has a UNIQUE constraint on (track_id, cluster_id)
            assert(!params.track.isValid() || params.sortMethod != ClusterSortMethod::TrackCountDesc);
            if (joinTracks && !params.track.isValid())
                query.groupBy("c.id");

            return query;
        }

        template<typename ResultType>
        Wt::Dbo::Query<ResultType> createQuery(ISession& session, const Cluster::FindParameters& params)
        {
            std::string_view itemToSelect;

            if constexpr (std::is_same_v<ResultType, ClusterId>)
                itemToSelect = "c.id";
            else if constexpr (std::is_same_v<ResultType, Wt::Dbo::ptr<dbo::Cluster>>)
                itemToSelect = "c";
            else
                static_assert(core::utils::dependent_false_v<ResultType>, "Unhandled type");

            return createQuery<ResultType>(session, itemToSelect, params);
        }
    } // namespace

    Cluster::Cluster(std::string_view name)
    {
        setName(name);
    }

    void Cluster::setName(std::string_view name)
    {
        // Truncating could give different names the same folded name, which uniquely identifies clusters within a cluster type: throw instead
        if (name.size() > maxNameLength)
            throw Exception{ "Cluster name is too long: " + std::string{ name } + "'" };
        _name = name;
    }

    dbo::Cluster::Cluster(Wt::Dbo::ptr<ClusterType> type, std::string_view name)
        : db::Cluster{ name }
        , _clusterType{ std::move(type) }
    {
    }

    void dbo::Cluster::updateFoldedNames()
    {
        _foldedName = core::stringUtils::foldForComparison(_name);
    }

    Cluster Cluster::create(ISession& session, ClusterTypeId type, std::string_view name)
    {
        return utils::addObject(session, std::unique_ptr<dbo::Cluster>{ new dbo::Cluster{ getDboSession(session)->loadLazy<dbo::ClusterType>(type.getValue()), name } });
    }

    void Cluster::destroy(ISession& session, std::span<const ClusterId> ids)
    {
        utils::destroyObjects<dbo::Cluster>(session, ids);
    }

    std::size_t Cluster::getCount(ISession& session)
    {
        checkReadTransaction(session);

        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(*) FROM cluster"));
    }

    std::vector<ClusterId> Cluster::findIds(ISession& session, const FindParameters& params)
    {
        checkReadTransaction(session);
        auto query{ createQuery<ClusterId>(session, params) };

        return utils::execRangeQuery<ClusterId>(query, params.range);
    }

    void Cluster::find(ISession& session, const FindParameters& params, const std::function<void(const Cluster& cluster)>& _func)
    {
        checkReadTransaction(session);
        auto query{ createQuery<Wt::Dbo::ptr<dbo::Cluster>>(session, params) };

        return utils::forEachQueryObject(query, _func);
    }

    std::vector<ClusterId> Cluster::findOrphanIds(ISession& session, std::optional<Range> range)
    {
        checkReadTransaction(session);
        auto query{ getDboSession(session)->query<ClusterId>("SELECT DISTINCT c.id FROM cluster c WHERE NOT EXISTS(SELECT 1 FROM track_cluster t_c WHERE t_c.cluster_id = c.id)") };

        return utils::execRangeQuery<ClusterId>(query, range);
    }

    std::optional<Cluster> Cluster::findByFoldedName(ISession& session, ClusterTypeId type, std::string_view name)
    {
        checkReadTransaction(session);

        if (name.size() > maxNameLength)
            throw Exception{ "Requested Cluster name is too long: " + std::string{ name } + "'" };

        return utils::fetchQuerySingleObject(getDboSession(session)->query<Wt::Dbo::ptr<dbo::Cluster>>("SELECT c FROM cluster c").where("c.folded_name = ?").bind(core::stringUtils::foldForComparison(name)).where("c.cluster_type_id = ?").bind(type));
    }

    void Cluster::update(ISession& session, const Cluster& cluster)
    {
        utils::updateObject<dbo::Cluster>(session, cluster);
    }

    std::optional<Cluster> Cluster::find(ISession& session, ClusterId id)
    {
        checkReadTransaction(session);
        if (!id.isValid())
            return std::nullopt;

        return utils::fetchQuerySingleObject(getDboSession(session)->find<dbo::Cluster>().where("id = ?").bind(id));
    }

    std::size_t Cluster::computeTrackCount(ISession& session, ClusterId id)
    {
        checkReadTransaction(session);

        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(t.id) FROM track t INNER JOIN track_cluster t_c ON t_c.track_id = t.id").where("t_c.cluster_id = ?").bind(id));
    }

    std::size_t Cluster::computeReleaseCount(ISession& session, ClusterId id)
    {
        checkReadTransaction(session);

        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(DISTINCT t.release_id) FROM track t INNER JOIN track_cluster t_c ON t_c.track_id = t.id").where("t_c.cluster_id = ?").bind(id));
    }

    void Cluster::addTrack(ISession& session, ClusterId id, TrackId track)
    {
        utils::modifyObject<dbo::Cluster>(session, id)._tracks.insert(getDboSession(session)->loadLazy<dbo::Track>(track.getValue()));
    }

    ClusterType::ClusterType(std::string_view name)
        : _name{ name }
    {
        // As we use the name to uniquely identify cluster types, we must throw
        if (name.size() > maxNameLength)
            throw Exception{ "ClusterType name is too long: " + std::string{ name } + "'" };
    }

    ClusterType ClusterType::create(ISession& session, std::string_view name)
    {
        return utils::addObject(session, std::unique_ptr<dbo::ClusterType>{ new dbo::ClusterType{ name } });
    }

    void ClusterType::destroy(ISession& session, std::span<const ClusterTypeId> ids)
    {
        utils::destroyObjects<dbo::ClusterType>(session, ids);
    }

    std::size_t ClusterType::getCount(ISession& session)
    {
        checkReadTransaction(session);

        return utils::fetchQuerySingleResult(getDboSession(session)->query<int>("SELECT COUNT(*) FROM cluster_type"));
    }

    std::vector<ClusterTypeId> ClusterType::findOrphanIds(ISession& session, std::optional<Range> range)
    {
        checkReadTransaction(session);

        auto query{ getDboSession(session)->query<ClusterTypeId>(
                                              "SELECT c_t.id from cluster_type c_t"
                                              " LEFT OUTER JOIN cluster c ON c_t.id = c.cluster_type_id")
                        .where("c.id IS NULL") };

        return utils::execRangeQuery<ClusterTypeId>(query, range);
    }

    std::vector<ClusterTypeId> ClusterType::findUsed(ISession& session, std::optional<Range> range)
    {
        checkReadTransaction(session);

        auto query{ getDboSession(session)->query<ClusterTypeId>(
                                              "SELECT DISTINCT c_t.id from cluster_type c_t")
                        .join("cluster c ON c_t.id = c.cluster_type_id") };

        return utils::execRangeQuery<ClusterTypeId>(query, range);
    }

    void ClusterType::find(ISession& session, const std::function<void(const ClusterType&)>& func)
    {
        checkReadTransaction(session);

        auto query{ getDboSession(session)->find<dbo::ClusterType>() };
        return utils::forEachQueryObject(query, func);
    }

    std::optional<ClusterType> ClusterType::find(ISession& session, std::string_view name)
    {
        checkReadTransaction(session);

        if (name.size() > maxNameLength)
            throw Exception{ "Requested ClusterType name is too long: " + std::string{ name } + "'" };

        return utils::fetchQuerySingleObject(getDboSession(session)->find<dbo::ClusterType>().where("name = ?").bind(name));
    }

    std::optional<ClusterType> ClusterType::find(ISession& session, ClusterTypeId id)
    {
        checkReadTransaction(session);
        if (!id.isValid())
            return std::nullopt;

        return utils::fetchQuerySingleObject(getDboSession(session)->find<dbo::ClusterType>().where("id = ?").bind(id));
    }

    std::vector<ClusterTypeId> ClusterType::findIds(ISession& session, std::optional<Range> range)
    {
        checkReadTransaction(session);

        auto query{ getDboSession(session)->query<ClusterTypeId>("SELECT id from cluster_type") };

        return utils::execRangeQuery<ClusterTypeId>(query, range);
    }

} // namespace lms::db
