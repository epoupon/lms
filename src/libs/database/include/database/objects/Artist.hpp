/*
 * Copyright (C) 2015 Emeric Poupon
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

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Wt/WDateTime.h>

#include "core/UUID.hpp"

#include "database/IdRange.hpp"
#include "database/Types.hpp"
#include "database/objects/ArtistId.hpp"
#include "database/objects/ArtworkId.hpp"
#include "database/objects/FilterExpr.hpp"
#include "database/objects/MediaLibraryId.hpp"
#include "database/objects/ReleaseId.hpp"
#include "database/objects/TrackId.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/UserId.hpp"
#include "database/objects/detail/Object.hpp"

namespace lms::db
{
    class ISession;
    class Track;
    class User;

    class Artist : public detail::Object<Artist, ArtistId>
    {
    public:
        static constexpr std::size_t maxNameLength{ 512 };

        struct FindParameters
        {
            std::optional<FilterExpr> filter;                       // if set, artists must have a track matching this expression: a track they are track artist of, or a track of a release they are release artist of (only the former, with this link type, if trackArtistLinkType is set; only the latter if releaseArtistsOnly)
            UserId filterUser;                                      // required if filter has per-user fields
            std::vector<std::string_view> keywords;                 // if non empty, name must match all of these keywords (on either name field OR sort name field)
            bool releaseArtistsOnly{};                              // if set, only release artists
            std::optional<TrackArtistLinkType> trackArtistLinkType; // if set, only artists that have produced at least one track with this link type
            ArtistSortMethod sortMethod{ ArtistSortMethod::None };  // the date sorts consider the tracks the artist is track artist of, and the ones of the releases it is release artist of (only the former, with this link type, if trackArtistLinkType is set; only the latter if releaseArtistsOnly), and among them only the ones matching the filter
            std::optional<Range> range;
            UserId feedbackUser;                        // if valid, only artists that have feedback from this user
            std::optional<FeedbackValue> feedbackValue; // if set, only artists with feedback matching this value (any user, unless feedbackUser is also set)
            TrackId track;                              // artists involved in this track, in tag order unless sorted
            ReleaseId release;                          // artists involved in this release, in tag order unless sorted: requires either releaseArtistsOnly or trackArtistLinkType

            FindParameters& setFilter(std::optional<FilterExpr> _filter, UserId _user = {})
            {
                filter = std::move(_filter);
                filterUser = _user;
                return *this;
            }
            FindParameters& setKeywords(const std::vector<std::string_view>& _keywords)
            {
                keywords = _keywords;
                return *this;
            }
            FindParameters& setReleaseArtistsOnly(bool _releaseArtistsOnly)
            {
                releaseArtistsOnly = _releaseArtistsOnly;
                return *this;
            }
            FindParameters& setTrackArtistLinkType(std::optional<TrackArtistLinkType> _trackArtistLinkType)
            {
                trackArtistLinkType = _trackArtistLinkType;
                return *this;
            }
            FindParameters& setSortMethod(ArtistSortMethod _sortMethod)
            {
                sortMethod = _sortMethod;
                return *this;
            }
            FindParameters& setRange(std::optional<Range> _range)
            {
                range = _range;
                return *this;
            }
            FindParameters& setFeedbackUser(UserId _user)
            {
                feedbackUser = _user;
                return *this;
            }
            FindParameters& setFeedbackValue(std::optional<FeedbackValue> _value)
            {
                feedbackValue = _value;
                return *this;
            }
            FindParameters& setRelease(ReleaseId _release)
            {
                release = _release;
                return *this;
            }
            FindParameters& setTrack(TrackId _track)
            {
                track = _track;
                return *this;
            }
        };

        static Artist create(ISession& session, const std::string& name, const std::optional<core::UUID>& mbid = std::nullopt);
        static void destroy(ISession& session, std::span<const ArtistId> ids);

        // Accessors
        static std::size_t getCount(ISession& session);
        static std::size_t getCount(ISession& session, const FindParameters& params);
        static std::optional<Artist> find(ISession& session, const core::UUID& MBID);
        static std::optional<Artist> find(ISession& session, ArtistId id);
        static std::vector<Artist> find(ISession& session, std::string_view name); // exact match on name field
        static void find(ISession& session, ArtistId& lastRetrievedArtist, std::size_t count, const std::function<void(const Artist&)>& func, MediaLibraryId library = {});
        static void find(ISession& session, const IdRange<ArtistId>& idRange, const std::function<void(const Artist&)>& func);
        static std::vector<Artist> find(ISession& session, const FindParameters& params);
        static void find(ISession& session, const FindParameters& params, const std::function<void(const Artist&)>& func);
        static IdRange<ArtistId> findNextIdRange(ISession& session, ArtistId lastRetrievedId, std::size_t count);
        static std::vector<ArtistId> findIds(ISession& session, const FindParameters& params);
        static std::vector<ArtistId> findOrphanIds(ISession& session, std::optional<Range> range = std::nullopt); // No track related
        static bool exists(ISession& session, ArtistId id);
        static void findNameUpdates(ISession& session, const std::function<void(const Artist& artist, std::string_view newName, std::string_view newSortName)>& func);
        static std::optional<Artist> findMergeTarget(ISession& session, std::string_view name, const ArtistMergeOptions& mergeOptions); // artist the scanner attaches a name without MBID to

        // Updates
        static void update(ISession& session, const Artist& artist);
        static void updatePreferredArtwork(ISession& session, ArtistId artistId, ArtworkId artworkId);

        // Accessors
        const std::string& getName() const { return _name; }
        const std::string& getSortName() const { return _sortName; }
        std::optional<core::UUID> getMBID() const { return _mbid; }
        bool hasMBID() const { return _mbid.has_value(); }
        ArtworkId getPreferredArtworkId() const { return _preferredArtworkId; }

        void setName(std::string_view name);
        void setMBID(const std::optional<core::UUID>& mbid) { _mbid = mbid; }
        void setSortName(std::string_view sortName);
        void setPreferredArtwork(ArtworkId artwork) { _preferredArtworkId = artwork; }

    protected:
        Artist() = default;
        // Create
        Artist(const std::string& name, const std::optional<core::UUID>& MBID = {});

        std::string _name;
        std::string _sortName;
        std::optional<core::UUID> _mbid;

        ArtworkId _preferredArtworkId;
    };
} // namespace lms::db
