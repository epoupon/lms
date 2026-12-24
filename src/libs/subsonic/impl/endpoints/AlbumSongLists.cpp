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

#include "AlbumSongLists.hpp"

#include <algorithm>

#include "core/Service.hpp"
#include "database/ISession.hpp"
#include "database/Types.hpp"
#include "database/objects/Artist.hpp"
#include "database/objects/Genre.hpp"
#include "database/objects/Listen.hpp"
#include "database/objects/Release.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/User.hpp"
#include "services/scrobbling/IScrobblingService.hpp"

#include "ParameterParsing.hpp"
#include "SubsonicId.hpp"
#include "responses/Album.hpp"
#include "responses/Artist.hpp"
#include "responses/Song.hpp"

namespace lms::api::subsonic
{
    using namespace db;

    namespace
    {
        Response handleGetAlbumListRequestCommon(RequestContext& context, bool id3)
        {
            // Mandatory params
            const std::string type{ getMandatoryParameterAs<std::string>(context.getParameters(), "type") };

            // Optional params
            const MediaLibraryId mediaLibraryId{ getParameterAs<MediaLibraryId>(context.getParameters(), "musicFolderId").value_or(MediaLibraryId{}) };
            const std::size_t size{ getParameterAs<std::size_t>(context.getParameters(), "size").value_or(10) };
            const std::size_t offset{ getParameterAs<std::size_t>(context.getParameters(), "offset").value_or(0) };
            if (size > defaultMaxCountSize)
                throw ParameterValueTooHighGenericError{ "size", defaultMaxCountSize };

            const Range range{ offset, size };

            std::vector<ReleaseId> releases;

            auto transaction{ context.getDbSession().createReadTransaction() };

            if (type == "alphabeticalByName")
            {
                Release::FindParameters params;
                params.setSortMethod(ReleaseSortMethod::SortName);
                params.setRange(range);
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Release::findIds(context.getDbSession(), params);
            }
            else if (type == "alphabeticalByArtist")
            {
                Release::FindParameters params;
                params.setSortMethod(ReleaseSortMethod::ArtistNameThenName);
                params.setRange(range);
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Release::findIds(context.getDbSession(), params);
            }
            else if (type == "byGenre")
            {
                // Mandatory param
                const std::string genre{ getMandatoryParameterAs<std::string>(context.getParameters(), "genre") };

                if (const std::optional<Genre> genreObj{ Genre::findByFoldedName(context.getDbSession(), genre) })
                {
                    FilterExpr filter{ FilterExpr::equal(genreObj->getId()) };
                    if (mediaLibraryId.isValid())
                        filter = FilterExpr::And({ filter, FilterExpr::equal(mediaLibraryId) });

                    Release::FindParameters params;
                    params.setFilter(std::move(filter));
                    params.setSortMethod(ReleaseSortMethod::SortName);
                    params.setRange(range);

                    releases = Release::findIds(context.getDbSession(), params);
                }
            }
            else if (type == "byYear")
            {
                const int fromYear{ getMandatoryParameterAs<int>(context.getParameters(), "fromYear") };
                const int toYear{ getMandatoryParameterAs<int>(context.getParameters(), "toYear") };

                Release::FindParameters params;
                params.setSortMethod(fromYear > toYear ? ReleaseSortMethod::OriginalDateDesc : ReleaseSortMethod::OriginalDate);
                params.setRange(range);

                FilterExpr filter{ FilterExpr::condition(IntegerCondition{ IntegerField::OriginalYear, FilterOperator::Between, FilterRange<std::int64_t>{ std::min(fromYear, toYear), std::max(fromYear, toYear) } }) };
                if (mediaLibraryId.isValid())
                    filter = FilterExpr::And({ filter, FilterExpr::equal(mediaLibraryId) });
                params.setFilter(std::move(filter));

                releases = Release::findIds(context.getDbSession(), params);
            }
            else if (type == "frequent")
            {
                Listen::StatsFindParameters params;
                params.setUser(context.getUser()->getId());
                params.setRange(range);
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Listen::getTopReleases(context.getDbSession(), params);
            }
            else if (type == "newest")
            {
                Release::FindParameters params;
                params.setSortMethod(ReleaseSortMethod::AddedDesc);
                params.setRange(range);
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Release::findIds(context.getDbSession(), params);
            }
            else if (type == "random")
            {
                // Random results are paginated, but there is no acceptable way to handle the pagination params without repeating some albums
                // (no seed provided by subsonic, ot it would require to store some kind of context for each user/client when iterating over the random albums)
                Release::FindParameters params;
                params.setSortMethod(ReleaseSortMethod::Random);
                params.setRange(Range{ 0, size });
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Release::findIds(context.getDbSession(), params);
            }
            else if (type == "recent")
            {
                Listen::StatsFindParameters params;
                params.setUser(context.getUser()->getId());
                params.setRange(range);
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Listen::getRecentReleases(context.getDbSession(), params);
            }
            else if (type == "starred")
            {
                Release::FindParameters params;
                params.setFeedbackUser(context.getUser()->getId());
                params.setFeedbackValue(db::FeedbackValue::Loved);
                params.setSortMethod(ReleaseSortMethod::FeedbackDateDesc);
                params.setRange(range);
                if (mediaLibraryId.isValid())
                    params.setFilter(FilterExpr::equal(mediaLibraryId));

                releases = Release::findIds(context.getDbSession(), params);
            }
            else
            {
                throw NotImplementedGenericError{};
            }

            Response response{ Response::createOkResponse() };
            Response::Node& albumListNode{ response.createNode(id3 ? Response::Node::Key{ "albumList2" } : Response::Node::Key{ "albumList" }) };

            for (const ReleaseId releaseId : releases)
            {
                if (const std::optional<Release> release{ Release::find(context.getDbSession(), releaseId) })
                    albumListNode.addArrayChild("album", createAlbumNode(context, *release, id3));
            }

            return response;
        }

        Response handleGetStarredRequestCommon(RequestContext& context, bool id3)
        {
            // Optional parameters
            const MediaLibraryId mediaLibrary{ getParameterAs<MediaLibraryId>(context.getParameters(), "musicFolderId").value_or(MediaLibraryId{}) };

            auto transaction{ context.getDbSession().createReadTransaction() };

            Response response{ Response::createOkResponse() };
            Response::Node& starredNode{ response.createNode(id3 ? Response::Node::Key{ "starred2" } : Response::Node::Key{ "starred" }) };

            // We don't support starring directories
            if (id3)
            {
                Artist::FindParameters artistFindParams;
                artistFindParams.setFeedbackUser(context.getUser()->getId());
                artistFindParams.setFeedbackValue(db::FeedbackValue::Loved);
                artistFindParams.setSortMethod(ArtistSortMethod::SortName);
                if (mediaLibrary.isValid())
                    artistFindParams.setFilter(FilterExpr::equal(mediaLibrary));

                for (const ArtistId artistId : Artist::findIds(context.getDbSession(), artistFindParams))
                {
                    if (auto artist{ Artist::find(context.getDbSession(), artistId) })
                        starredNode.addArrayChild("artist", createArtistNode(context, *artist));
                }
            }

            Release::FindParameters releaseFindParameters;
            releaseFindParameters.setFeedbackUser(context.getUser()->getId());
            releaseFindParameters.setFeedbackValue(db::FeedbackValue::Loved);
            releaseFindParameters.setSortMethod(ReleaseSortMethod::FeedbackDateDesc);
            if (mediaLibrary.isValid())
                releaseFindParameters.setFilter(FilterExpr::equal(mediaLibrary));

            for (const ReleaseId releaseId : Release::findIds(context.getDbSession(), releaseFindParameters))
            {
                if (const std::optional<Release> release{ Release::find(context.getDbSession(), releaseId) })
                    starredNode.addArrayChild("album", createAlbumNode(context, *release, id3));
            }

            Track::FindParameters trackFindParameters;
            trackFindParameters.setFeedbackUser(context.getUser()->getId());
            trackFindParameters.setFeedbackValue(db::FeedbackValue::Loved);
            trackFindParameters.setSortMethod(TrackSortMethod::FeedbackDateDesc);
            if (mediaLibrary.isValid())
                trackFindParameters.setFilter(FilterExpr::equal(mediaLibrary));

            for (const TrackId trackId : Track::findIds(context.getDbSession(), trackFindParameters))
            {
                if (auto track{ Track::find(context.getDbSession(), trackId) })
                    starredNode.addArrayChild("song", createSongNode(context, *track));
            }

            return response;
        }
    } // namespace

    Response handleGetAlbumListRequest(RequestContext& context)
    {
        return handleGetAlbumListRequestCommon(context, false /* no id3 */);
    }

    Response handleGetAlbumList2Request(RequestContext& context)
    {
        return handleGetAlbumListRequestCommon(context, true /* id3 */);
    }

    Response handleGetRandomSongsRequest(RequestContext& context)
    {
        // Optional params
        const MediaLibraryId mediaLibraryId{ getParameterAs<MediaLibraryId>(context.getParameters(), "musicFolderId").value_or(MediaLibraryId{}) };
        std::size_t size{ getParameterAs<std::size_t>(context.getParameters(), "size").value_or(50) };
        if (size > defaultMaxCountSize)
            throw ParameterValueTooHighGenericError{ "size", defaultMaxCountSize };

        Response response{ Response::createOkResponse() };
        Response::Node& randomSongsNode{ response.createNode("randomSongs") };

        auto transaction{ context.getDbSession().createReadTransaction() };

        Track::FindParameters params;
        params.setSortMethod(TrackSortMethod::Random);
        params.setRange(Range{ 0, size });
        if (mediaLibraryId.isValid())
            params.setFilter(FilterExpr::equal(mediaLibraryId));

        Track::find(context.getDbSession(), params, [&](const Track& track) {
            randomSongsNode.addArrayChild("song", createSongNode(context, track));
        });

        return response;
    }

    Response handleGetSongsByGenreRequest(RequestContext& context)
    {
        // Mandatory params
        std::string genre{ getMandatoryParameterAs<std::string>(context.getParameters(), "genre") };

        // Optional params
        const MediaLibraryId mediaLibrary{ getParameterAs<MediaLibraryId>(context.getParameters(), "musicFolderId").value_or(MediaLibraryId{}) };
        std::size_t count{ getParameterAs<std::size_t>(context.getParameters(), "count").value_or(10) };
        if (count > defaultMaxCountSize)
            throw ParameterValueTooHighGenericError{ "count", defaultMaxCountSize };

        std::size_t offset{ getParameterAs<std::size_t>(context.getParameters(), "offset").value_or(0) };

        auto transaction{ context.getDbSession().createReadTransaction() };

        const std::optional<Genre> genreObj{ Genre::findByFoldedName(context.getDbSession(), genre) };
        if (!genreObj)
            throw RequestedDataNotFoundError{};

        Response response{ Response::createOkResponse() };
        Response::Node& songsByGenreNode{ response.createNode("songsByGenre") };

        FilterExpr filter{ FilterExpr::equal(genreObj->getId()) };
        if (mediaLibrary.isValid())
            filter = FilterExpr::And({ filter, FilterExpr::equal(mediaLibrary) });

        Track::FindParameters params;
        params.setFilter(std::move(filter));
        params.setRange(Range{ offset, count });

        Track::find(context.getDbSession(), params, [&](const Track& track) {
            songsByGenreNode.addArrayChild("song", createSongNode(context, track));
        });

        return response;
    }

    Response handleGetNowPlayingRequest(RequestContext& context)
    {
        Response response{ Response::createOkResponse() };
        Response::Node& nowPlayingNode{ response.createNode("nowPlaying") };

        scrobbling::IScrobblingService& scrobblingService{ *core::Service<scrobbling::IScrobblingService>::get() };

        const auto now{ scrobbling::IScrobblingService::Clock::now() };

        scrobblingService.visitNowPlayingListens([&](scrobbling::IScrobblingService::Clock::time_point startedAt, const scrobbling::Listen& listen) {
            auto transaction{ context.getDbSession().createReadTransaction() };

            // A regular user can only see his own now playing entry
            if (!context.getUser()->isAdmin() && listen.userId != context.getUser()->getId())
                return;

            const std::optional<User> user{ User::find(context.getDbSession(), listen.userId) };
            if (!user)
                return;

            const std::optional<Track> track{ Track::find(context.getDbSession(), listen.trackId) };
            if (!track)
                return;

            auto NowPlayingEntryNode{ createSongNode(context, *track) };
            NowPlayingEntryNode.setAttribute("username", user->getLoginName());
            NowPlayingEntryNode.setAttribute("minutesAgo", static_cast<int>(std::chrono::duration_cast<std::chrono::minutes>(now - startedAt).count()));
            NowPlayingEntryNode.setAttribute("playerId", user->getId().getValue()); // not sure what to put here

            nowPlayingNode.addArrayChild("song", std::move(NowPlayingEntryNode));
        });

        return response;
    }

    Response handleGetStarredRequest(RequestContext& context)
    {
        return handleGetStarredRequestCommon(context, false /* no id3 */);
    }

    Response handleGetStarred2Request(RequestContext& context)
    {
        return handleGetStarredRequestCommon(context, true /* id3 */);
    }

} // namespace lms::api::subsonic