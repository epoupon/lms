/*
 * Copyright (C) 2021 Emeric Poupon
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

#include "Common.hpp"

#include "database/objects/ReleaseArtistLink.hpp"

namespace lms::db::tests
{
    TEST_F(DatabaseFixture, ReleaseArtistLink)
    {
        ScopedRelease release{ session, "MyRelease" };
        ScopedTrack track{ session };
        ScopedArtist artist{ session, "MyArtist" };

        {
            auto transaction{ session.createReadTransaction() };
            bool visited{};
            ReleaseArtistLink::find(session, release.getId(), [&](const ReleaseArtistLink&) {
                visited = true;
            });
            EXPECT_FALSE(visited);
        }

        {
            auto transaction{ session.createWriteTransaction() };

            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setRelease(release.getId());
            Track::update(session, *updatedTrack);
            ReleaseArtistLink::create(session, release.getId(), artist.getId(), false);
        }

        {
            auto transaction{ session.createReadTransaction() };

            std::vector<ReleaseArtistLink> links;
            ReleaseArtistLink::find(session, release.getId(), [&](const ReleaseArtistLink& link) {
                links.push_back(link);
            });
            ASSERT_EQ(links.size(), 1);
            EXPECT_EQ(links[0].getArtistId(), artist.getId());
        }
    }

    TEST_F(DatabaseFixture, ReleaseArtistLink_findWithOutdatedArtist)
    {
        ScopedRelease release{ session, "MyRelease" };
        ScopedArtist artist1{ session, "MyArtist" };
        ScopedArtist artist2{ session, "MYARTIST" };

        {
            auto transaction{ session.createWriteTransaction() };
            ReleaseArtistLink link{ ReleaseArtistLink::create(session, release.getId(), artist2.getId(), false) };
            link.setArtistName("MYARTIST");
            ReleaseArtistLink::update(session, link);
        }

        const auto isOutdated{ [&](const ArtistMergeOptions& mergeOptions) {
            auto transaction{ session.createReadTransaction() };

            ReleaseArtistLinkId lastRetrievedId;
            bool found{};
            ReleaseArtistLink::findWithOutdatedArtist(session, lastRetrievedId, 1, mergeOptions, [&](const ReleaseArtistLink&) { found = true; });
            return found;
        } };

        EXPECT_FALSE(isOutdated(ArtistMergeOptions{ .allowMBIDArtistMerge = true, .allowFoldedArtistNameMerge = false }));
        EXPECT_TRUE(isOutdated(ArtistMergeOptions{ .allowMBIDArtistMerge = true, .allowFoldedArtistNameMerge = true }));

        {
            auto transaction{ session.createWriteTransaction() };
            Artist updatedArtist{ *artist2.get() };
            updatedArtist.setName("Other Artist");
            Artist::update(session, updatedArtist);
        }

        EXPECT_TRUE(isOutdated(ArtistMergeOptions{ .allowMBIDArtistMerge = true, .allowFoldedArtistNameMerge = false }));
    }
} // namespace lms::db::tests