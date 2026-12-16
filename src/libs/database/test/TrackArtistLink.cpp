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

#include <array>

#include "Common.hpp"

#include "database/Types.hpp"
#include "database/objects/TrackArtistLink.hpp"

namespace lms::db::tests
{
    TEST_F(DatabaseFixture, TrackArtistLink_findArtistNameNoLongerMatch)
    {
        ScopedTrack track{ session };
        ScopedArtist artist{ session, "MyArtist" };

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink link{ TrackArtistLink::create(session, track.getId(), artist.getId(), TrackArtistLinkType::Artist, false) };
            link.setArtistName("MyArtist");
            TrackArtistLink::update(session, link);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            TrackArtistLink::findArtistNameNoLongerMatch(session, std::nullopt, [&](const TrackArtistLink&) {
                visited = true;
            });
            ASSERT_FALSE(visited);
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Artist> updatedArtist{ artist.get() };
            updatedArtist->setName("MyArtist2");
            Artist::update(session, *updatedArtist);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            TrackArtistLink::findArtistNameNoLongerMatch(session, std::nullopt, [&](const TrackArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }
    }

    TEST_F(DatabaseFixture, TrackArtistLink_findWithArtistNameAmbiguity_split)
    {
        ScopedTrack track{ session };
        ScopedArtist artist1{ session, "MyArtist", core::UUID::fromString("b227426f-98b8-4b39-b3a7-ff25e7711e9b") };

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink link{ TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Artist, false) };
            link.setArtistName("MyArtist");
            TrackArtistLink::update(session, link);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const TrackArtistLink&) {
                visited = true;
            });
            ASSERT_FALSE(visited);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const TrackArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }

        ScopedArtist artist2{ session, "MyArtist", core::UUID::fromString("97d1fb6f-db09-4760-b0b3-816559bcb632") };
        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const TrackArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }
        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const TrackArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }
    }

    TEST_F(DatabaseFixture, TrackArtistLink_findWithArtistNameAmbiguity_merge)
    {
        ScopedTrack track{ session };
        ScopedArtist artist1{ session, "MyArtist" };

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink link{ TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Artist, false) };
            link.setArtistName("MyArtist");
            TrackArtistLink::update(session, link);
        }

        {
            auto transaction{ session.createReadTransaction() };

            {
                bool visited{};
                TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const TrackArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
            {
                bool visited{};
                TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const TrackArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
        }

        ScopedArtist artist2{ session, "MyArtist", core::UUID::fromString("97d1fb6f-db09-4760-b0b3-816559bcb632") };
        {
            auto transaction{ session.createReadTransaction() };

            {
                bool visited{};
                TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const TrackArtistLink&) {
                    visited = true;
                });
                ASSERT_TRUE(visited);
            }
            {
                bool visited{};
                TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const TrackArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
        }

        ScopedArtist artist3{ session, "MyArtist", core::UUID::fromString("3d46c4fb-110d-4d4f-a2d5-5ca57ef1d582") };
        {
            auto transaction{ session.createReadTransaction() };

            {
                bool visited{};
                TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const TrackArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
            {
                bool visited{};
                TrackArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const TrackArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
        }
    }

    TEST_F(DatabaseFixture, Track_getArtists_typeFilterAndOrder)
    {
        ScopedTrack track{ session };
        ScopedArtist artist1{ session, "Artist1" };
        ScopedArtist artist2{ session, "Artist2" };

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Artist, false);
            TrackArtistLink::create(session, track.getId(), artist2.getId(), TrackArtistLinkType::Artist, false);
            TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Mixer, false);
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto artistLinks{ Artist::find(session, Artist::FindParameters{}.setTrack(track.getId()).setTrackArtistLinkType(TrackArtistLinkType::Artist)) };
            ASSERT_EQ(artistLinks.size(), 2);
            EXPECT_EQ(artistLinks[0].getId(), artist1.getId());
            EXPECT_EQ(artistLinks[1].getId(), artist2.getId());

            const auto mixerLinks{ Artist::find(session, Artist::FindParameters{}.setTrack(track.getId()).setTrackArtistLinkType(TrackArtistLinkType::Mixer)) };
            ASSERT_EQ(mixerLinks.size(), 1);
            EXPECT_EQ(mixerLinks[0].getId(), artist1.getId());

            const auto noFilter{ Artist::find(session, Artist::FindParameters{}.setTrack(track.getId())) };
            EXPECT_EQ(noFilter.size(), 2);
        }
    }

    TEST_F(DatabaseFixture, Track_getArtistIds_typeFilter)
    {
        ScopedTrack track{ session };
        ScopedArtist artist1{ session, "Artist1" };
        ScopedArtist artist2{ session, "Artist2" };

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Artist, false);
            TrackArtistLink::create(session, track.getId(), artist2.getId(), TrackArtistLinkType::Artist, false);
            TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Mixer, false);
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto artistIds{ Artist::findIds(session, Artist::FindParameters{}.setTrack(track.getId()).setTrackArtistLinkType(TrackArtistLinkType::Artist)) };
            ASSERT_EQ(artistIds.size(), 2);
            EXPECT_EQ(artistIds[0], artist1.getId());
            EXPECT_EQ(artistIds[1], artist2.getId());

            const auto mixerIds{ Artist::findIds(session, Artist::FindParameters{}.setTrack(track.getId()).setTrackArtistLinkType(TrackArtistLinkType::Mixer)) };
            ASSERT_EQ(mixerIds.size(), 1);
            EXPECT_EQ(mixerIds[0], artist1.getId());

            const auto noFilter{ Artist::findIds(session, Artist::FindParameters{}.setTrack(track.getId())) };
            EXPECT_EQ(noFilter.size(), 2);
        }
    }

    TEST_F(DatabaseFixture, Track_visitArtistLinks_orderedById)
    {
        ScopedTrack track{ session };
        ScopedArtist artist1{ session, "Artist1" };
        ScopedArtist artist2{ session, "Artist2" };

        TrackArtistLinkId link1Id;

        {
            auto transaction{ session.createWriteTransaction() };
            auto link1{ TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Artist, false) };
            link1Id = link1.getId();
            TrackArtistLink::create(session, track.getId(), artist2.getId(), TrackArtistLinkType::Artist, false);
        }

        {
            auto transaction{ session.createReadTransaction() };

            std::vector<db::TrackArtistLink> links;
            TrackArtistLink::find(session, TrackArtistLink::FindParameters{}.setTrack(track.getId()), [&](const db::TrackArtistLink& link) {
                links.push_back(link);
            });

            ASSERT_EQ(links.size(), 2);
            EXPECT_EQ(links[0].getArtistId(), artist1.getId());
            EXPECT_EQ(links[1].getArtistId(), artist2.getId());
        }

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink::destroy(session, std::array{ link1Id });
        }

        {
            auto transaction{ session.createWriteTransaction() };
            TrackArtistLink::create(session, track.getId(), artist1.getId(), TrackArtistLinkType::Artist, false);
        }

        // artist2's link has lower id, artist1's re-created link has higher id.
        {
            auto transaction{ session.createReadTransaction() };

            std::vector<db::TrackArtistLink> links;
            TrackArtistLink::find(session, TrackArtistLink::FindParameters{}.setTrack(track.getId()), [&](const db::TrackArtistLink& link) {
                links.push_back(link);
            });

            ASSERT_EQ(links.size(), 2);
            EXPECT_EQ(links[0].getArtistId(), artist2.getId());
            EXPECT_EQ(links[1].getArtistId(), artist1.getId());
        }
    }

} // namespace lms::db::tests