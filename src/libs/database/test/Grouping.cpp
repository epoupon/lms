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

#include "Common.hpp"

namespace lms::db::tests
{
    using ScopedGrouping = ScopedEntity<db::Grouping>;

    TEST_F(DatabaseFixture, Grouping_create)
    {
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Grouping::getCount(session), 0);
        }

        ScopedGrouping grouping{ session, "Soundtrack" };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Grouping::getCount(session), 1);

            const std::optional<Grouping> found{ Grouping::find(session, grouping.getId()) };
            ASSERT_TRUE(found);
            EXPECT_EQ(found->getName(), "Soundtrack");
        }
    }

    TEST_F(DatabaseFixture, Grouping_findByName)
    {
        ScopedGrouping grouping{ session, "Live" };

        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_TRUE(Grouping::findByFoldedName(session, "Live"));
            EXPECT_TRUE(Grouping::findByFoldedName(session, "live"));
            EXPECT_FALSE(Grouping::findByFoldedName(session, ""));
            EXPECT_FALSE(Grouping::findByFoldedName(session, "Liv"));
        }
    }

    TEST_F(DatabaseFixture, Grouping_orphan)
    {
        ScopedGrouping grouping{ session, "Podcast" };

        {
            auto transaction{ session.createReadTransaction() };
            const auto orphans{ Grouping::findOrphanIds(session) };
            ASSERT_EQ(orphans.size(), 1);
            EXPECT_EQ(orphans.front(), grouping.getId());
        }
    }

    TEST_F(DatabaseFixture, Grouping_singleTrack)
    {
        ScopedTrack track{ session };
        ScopedGrouping grouping1{ session, "Audiobook" };
        ScopedGrouping grouping2{ session, "Remix" };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Grouping::findOrphanIds(session).size(), 2);
            EXPECT_EQ(Grouping::findIds(session, Grouping::FindParameters{}.setTrack(track.getId())).size(), 0);
        }

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setGroupings(session, track.getId(), std::array{ grouping1.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto groupings{ Grouping::findIds(session, Grouping::FindParameters{}.setTrack(track.getId())) };
            ASSERT_EQ(groupings.size(), 1);
            EXPECT_EQ(groupings.front(), grouping1.getId());

            const auto orphans{ Grouping::findOrphanIds(session) };
            ASSERT_EQ(orphans.size(), 1);
            EXPECT_EQ(orphans.front(), grouping2.getId());
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(grouping1.getId()))) };
            ASSERT_EQ(tracks.size(), 1);
            EXPECT_EQ(tracks.front(), track.getId());

            const auto tracks2{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(grouping2.getId()))) };
            EXPECT_EQ(tracks2.size(), 0);
        }
    }

    TEST_F(DatabaseFixture, Grouping_multipleGroupingsOnTrack)
    {
        ScopedTrack track{ session };
        ScopedGrouping grouping1{ session, "Soundtrack" };
        ScopedGrouping grouping2{ session, "Live" };

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setGroupings(session, track.getId(), std::array{ grouping1.getId(), grouping2.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Grouping::findOrphanIds(session).size(), 0);

            const auto trackGroupings{ Grouping::findIds(session, Grouping::FindParameters{}.setTrack(track.getId())) };
            EXPECT_EQ(trackGroupings.size(), 2);
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(grouping1.getId()))) };
            ASSERT_EQ(tracks.size(), 1);
            EXPECT_EQ(tracks.front(), track.getId());

            const auto tracks2{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(grouping2.getId()))) };
            ASSERT_EQ(tracks2.size(), 1);
            EXPECT_EQ(tracks2.front(), track.getId());
        }
    }

    TEST_F(DatabaseFixture, Grouping_sortByName)
    {
        ScopedGrouping g1{ session, "Zzz" };
        ScopedGrouping g2{ session, "Aaa" };
        ScopedGrouping g3{ session, "Mmm" };

        {
            auto transaction{ session.createReadTransaction() };
            const auto groupings{ Grouping::findIds(session, Grouping::FindParameters{}.setSortMethod(GroupingSortMethod::Name)) };
            ASSERT_EQ(groupings.size(), 3);
            EXPECT_EQ(groupings[0], g2.getId());
            EXPECT_EQ(groupings[1], g3.getId());
            EXPECT_EQ(groupings[2], g1.getId());
        }
    }

    TEST_F(DatabaseFixture, Grouping_sortByTrackCount)
    {
        ScopedGrouping g1{ session, "Compilation" };
        ScopedGrouping g2{ session, "Live" };
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setGroupings(session, track1.getId(), std::array{ g1.getId() });
            Track::setGroupings(session, track2.getId(), std::array{ g1.getId() });
            Track::setGroupings(session, track3.getId(), std::array{ g2.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto groupings{ Grouping::findIds(session, Grouping::FindParameters{}.setSortMethod(GroupingSortMethod::TrackCountDesc)) };
            ASSERT_EQ(groupings.size(), 2);
            EXPECT_EQ(groupings[0], g1.getId());
            EXPECT_EQ(groupings[1], g2.getId());
        }
    }

    TEST_F(DatabaseFixture, Grouping_sortByTrackCount_artist)
    {
        ScopedGrouping g1{ session, "Compilation" };
        ScopedGrouping g2{ session, "Live" };
        ScopedArtist artist{ session, "MyArtist" };
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            // linked three times to the same track: it still is a single track, counted per link g1 would come first
            TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Artist);
            TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Composer);
            TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Lyricist);
            TrackArtistLink::create(session, track2.getId(), artist.getId(), TrackArtistLinkType::Artist);
            TrackArtistLink::create(session, track3.getId(), artist.getId(), TrackArtistLinkType::Artist);
            Track::setGroupings(session, track1.getId(), std::array{ g1.getId() });
            Track::setGroupings(session, track2.getId(), std::array{ g2.getId() });
            Track::setGroupings(session, track3.getId(), std::array{ g2.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto groupings{ Grouping::findIds(session, Grouping::FindParameters{}.setArtist(artist.getId()).setSortMethod(GroupingSortMethod::TrackCountDesc)) };
            ASSERT_EQ(groupings.size(), 2);
            EXPECT_EQ(groupings[0], g2.getId());
            EXPECT_EQ(groupings[1], g1.getId());
        }
    }
} // namespace lms::db::tests
