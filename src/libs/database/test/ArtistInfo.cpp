/*
 * Copyright (C) 2024 Emeric Poupon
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

#include "database/objects/Artist.hpp"
#include "database/objects/ArtistInfo.hpp"
#include "database/objects/Directory.hpp"

namespace lms::db::tests
{
    using ScopedArtistInfo = ScopedEntity<db::ArtistInfo>;
    using ScopedDirectory = ScopedEntity<db::Directory>;

    TEST_F(DatabaseFixture, ArtistInfo)
    {
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(ArtistInfo::getCount(session), 0);
        }

        ScopedArtistInfo artistInfo{ session };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(ArtistInfo::getCount(session), 1);
        }

        {
            auto transaction{ session.createReadTransaction() };

            const std::optional<ArtistInfo> dbArtistInfo{ ArtistInfo::find(session, artistInfo.getId()) };

            EXPECT_EQ(dbArtistInfo->getAbsoluteFilePath(), "");
            EXPECT_EQ(dbArtistInfo->getLastWriteTime(), Wt::WDateTime{});

            EXPECT_FALSE(dbArtistInfo->getArtistId().isValid());
            EXPECT_FALSE(dbArtistInfo->getDirectoryId().isValid());
            EXPECT_EQ(dbArtistInfo->getType(), "");
            EXPECT_EQ(dbArtistInfo->getGender(), "");
            EXPECT_EQ(dbArtistInfo->getDisambiguation(), "");
            EXPECT_EQ(dbArtistInfo->getBiography(), "");
        }

        ScopedArtist artist{ session, "MyArtist" };
        ScopedDirectory directory{ session, "/tmp" };

        const Wt::WDateTime dateTime{ Wt::WDate{ 2024, 30, 1 }, Wt::WTime{ 12, 58, 29 } };

        // Now change some values
        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<ArtistInfo> dbArtistInfo{ ArtistInfo::find(session, artistInfo.getId()) };

            dbArtistInfo->setAbsoluteFilePath("/tmp/artist.nfo");
            dbArtistInfo->setLastWriteTime(dateTime);

            dbArtistInfo->setArtist(artist.getId());
            dbArtistInfo->setDirectory(directory.getId());
            dbArtistInfo->setType("MyType");
            dbArtistInfo->setGender("MyGender");
            dbArtistInfo->setDisambiguation("MyDisambiguation");
            dbArtistInfo->setBiography("MyBiography");
            ArtistInfo::update(session, *dbArtistInfo);
        }

        // Check values are reflected
        {
            auto transaction{ session.createReadTransaction() };

            const std::optional<ArtistInfo> dbArtistInfo{ ArtistInfo::find(session, artistInfo.getId()) };

            EXPECT_EQ(dbArtistInfo->getAbsoluteFilePath(), "/tmp/artist.nfo");
            EXPECT_EQ(dbArtistInfo->getLastWriteTime(), dateTime);

            EXPECT_EQ(dbArtistInfo->getArtistId(), artist.getId());
            EXPECT_EQ(dbArtistInfo->getDirectoryId(), directory.getId());
            EXPECT_EQ(dbArtistInfo->getType(), "MyType");
            EXPECT_EQ(dbArtistInfo->getGender(), "MyGender");
            EXPECT_EQ(dbArtistInfo->getDisambiguation(), "MyDisambiguation");
            EXPECT_EQ(dbArtistInfo->getBiography(), "MyBiography");
        }

        {
            auto transaction{ session.createReadTransaction() };

            bool visited{};
            ArtistInfo::find(session, artist.getId(), [&](const ArtistInfo& dbArtistInfo) {
                EXPECT_EQ(dbArtistInfo.getId(), artistInfo.getId());
                visited = true;
            });
            EXPECT_TRUE(visited);
        }
    }

    TEST_F(DatabaseFixture, ArtistInfo_findWithOutdatedArtist)
    {
        ScopedArtistInfo artistInfo{ session };
        ScopedArtist artist1{ session, "MyArtist" };
        ScopedArtist artist2{ session, "MYARTIST" };

        {
            auto transaction{ session.createWriteTransaction() };
            ArtistInfo updatedArtistInfo{ *artistInfo.get() };
            updatedArtistInfo.setArtist(artist2.getId());
            updatedArtistInfo.setName("MYARTIST");
            ArtistInfo::update(session, updatedArtistInfo);
        }

        const auto isOutdated{ [&](const ArtistMergeOptions& mergeOptions) {
            auto transaction{ session.createReadTransaction() };

            ArtistInfoId lastRetrievedId;
            bool found{};
            ArtistInfo::findWithOutdatedArtist(session, lastRetrievedId, 1, mergeOptions, [&](const ArtistInfo&) { found = true; });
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

    TEST_F(DatabaseFixture, ArtistInfo_findAbsoluteFilePath)
    {
        ScopedArtistInfo artistInfo{ session };

        const std::filesystem::path absoluteFilePath{ "/path/to/artist.nfo" };
        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<ArtistInfo> updatedArtistInfo{ artistInfo.get() };
            updatedArtistInfo->setAbsoluteFilePath(absoluteFilePath);
            ArtistInfo::update(session, *updatedArtistInfo);
        }

        {
            auto transaction{ session.createReadTransaction() };

            ArtistInfoId lastRetrievedId;

            std::filesystem::path retrievedFilePath;
            ArtistInfo::findAbsoluteFilePath(session, lastRetrievedId, 1, [&](ArtistInfoId artistInfoId, const std::filesystem::path& filePath) {
                EXPECT_EQ(artistInfoId, artistInfo.getId());
                retrievedFilePath = filePath;
            });

            EXPECT_EQ(retrievedFilePath, absoluteFilePath);
        }
    }
} // namespace lms::db::tests