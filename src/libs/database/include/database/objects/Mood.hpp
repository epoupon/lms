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

#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "database/Types.hpp"
#include "database/objects/ArtistId.hpp"
#include "database/objects/MoodId.hpp"
#include "database/objects/ReleaseId.hpp"
#include "database/objects/TrackId.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/detail/Object.hpp"

namespace lms::db
{
    class ISession;

    class Mood : public detail::Object<Mood, MoodId>
    {
    public:
        static constexpr std::size_t maxNameLength{ 512 };

        struct FindParameters
        {
            std::optional<Range> range;
            MoodSortMethod sortMethod{ MoodSortMethod::None };
            ArtistId artist;   // if set, moods of tracks by this artist
            TrackId track;     // if set, moods of this track
            ReleaseId release; // if set, moods involved in this release

            FindParameters& setRange(std::optional<Range> _range)
            {
                range = _range;
                return *this;
            }
            FindParameters& setSortMethod(MoodSortMethod _method)
            {
                sortMethod = _method;
                return *this;
            }
            FindParameters& setTrack(TrackId _track)
            {
                track = _track;
                return *this;
            }
            FindParameters& setArtist(ArtistId _artist)
            {
                artist = _artist;
                return *this;
            }
            FindParameters& setRelease(ReleaseId _release)
            {
                release = _release;
                return *this;
            }
        };

        static Mood create(ISession& session, std::string_view name);
        static void destroy(ISession& session, std::span<const MoodId> ids);

        static std::size_t getCount(ISession& session);
        static std::vector<MoodId> findIds(ISession& session, const FindParameters& params);
        static void find(ISession& session, const FindParameters& params, const std::function<void(const Mood&)>& func);
        static std::optional<Mood> find(ISession& session, MoodId id);
        static std::optional<Mood> findByFoldedName(ISession& session, std::string_view name); // name is folded here
        static std::vector<MoodId> findOrphanIds(ISession& session, std::optional<Range> range = std::nullopt);

        static void update(ISession& session, const Mood& mood);

        std::string_view getName() const { return _name; }
        void setName(std::string_view name);

    protected:
        Mood() = default;
        explicit Mood(std::string_view name);

        std::string _name;
    };

} // namespace lms::db
