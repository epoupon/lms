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

    TEST_F(DatabaseFixture, ReleaseArtistLink_findArtistNameNoLongerMatch)
    {
        ScopedRelease release{ session, "MyRelease" };
        ScopedArtist artist{ session, "MyArtist" };

        {
            auto transaction{ session.createWriteTransaction() };
            ReleaseArtistLink link{ ReleaseArtistLink::create(session, release.getId(), artist.getId(), false) };
            link.setArtistName("MyArtist");
            ReleaseArtistLink::update(session, link);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            ReleaseArtistLink::findArtistNameNoLongerMatch(session, std::nullopt, [&](const ReleaseArtistLink&) {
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
            ReleaseArtistLink::findArtistNameNoLongerMatch(session, std::nullopt, [&](const ReleaseArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }
    }

    TEST_F(DatabaseFixture, ReleaseArtistLink_findWithArtistNameAmbiguity_split)
    {
        ScopedRelease release{ session, "MyRelease" };
        ScopedArtist artist1{ session, "MyArtist", core::UUID::fromString("b227426f-98b8-4b39-b3a7-ff25e7711e9b") };

        {
            auto transaction{ session.createWriteTransaction() };
            ReleaseArtistLink link{ ReleaseArtistLink::create(session, release.getId(), artist1.getId(), false) };
            link.setArtistName("MyArtist");
            ReleaseArtistLink::update(session, link);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const ReleaseArtistLink&) {
                visited = true;
            });
            ASSERT_FALSE(visited);
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const ReleaseArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }

        ScopedArtist artist2{ session, "MyArtist", core::UUID::fromString("97d1fb6f-db09-4760-b0b3-816559bcb632") };
        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const ReleaseArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }
        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const ReleaseArtistLink&) {
                visited = true;
            });
            ASSERT_TRUE(visited);
        }
    }

    TEST_F(DatabaseFixture, ReleaseArtistLink_findWithArtistNameAmbiguity_merge)
    {
        ScopedRelease release{ session, "MyRelease" };
        ScopedArtist artist1{ session, "MyArtist" };

        {
            auto transaction{ session.createWriteTransaction() };
            ReleaseArtistLink link{ ReleaseArtistLink::create(session, release.getId(), artist1.getId(), false) };
            link.setArtistName("MyArtist");
            ReleaseArtistLink::update(session, link);
        }

        {
            auto transaction{ session.createReadTransaction() };

            {
                bool visited{};
                ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const ReleaseArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
            {
                bool visited{};
                ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const ReleaseArtistLink&) {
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
                ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const ReleaseArtistLink&) {
                    visited = true;
                });
                ASSERT_TRUE(visited);
            }
            {
                bool visited{};
                ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const ReleaseArtistLink&) {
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
                ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ true }, [&](const ReleaseArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
            {
                bool visited{};
                ReleaseArtistLink::findWithArtistNameAmbiguity(session, std::nullopt, AllowArtistMBIDFallback{ false }, [&](const ReleaseArtistLink&) {
                    visited = true;
                });
                ASSERT_FALSE(visited);
            }
        }
    }
} // namespace lms::db::tests