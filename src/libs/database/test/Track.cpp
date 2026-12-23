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

#include <algorithm>
#include <array>

#include "database/objects/Artwork.hpp"
#include "database/objects/Image.hpp"
#include "database/objects/Movement.hpp"
#include "database/objects/TrackLyrics.hpp"
#include "database/objects/Work.hpp"

namespace lms::db::tests
{
    using ScopedArtwork = ScopedEntity<db::Artwork>;
    using ScopedGenre = ScopedEntity<db::Genre>;
    using ScopedGrouping = ScopedEntity<db::Grouping>;
    using ScopedImage = ScopedEntity<db::Image>;
    using ScopedLanguage = ScopedEntity<db::Language>;
    using ScopedMood = ScopedEntity<db::Mood>;
    using ScopedTrackLyrics = ScopedEntity<db::TrackLyrics>;
    using ScopedWork = ScopedEntity<db::Work>;

    TEST_F(DatabaseFixture, Track)
    {
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Track::find(session, Track::FindParameters{}).size(), 0);
            EXPECT_EQ(Track::findIds(session, Track::FindParameters{}).size(), 0);
            EXPECT_EQ(Track::getCount(session), 0);
            EXPECT_FALSE(Track::exists(session, 0));

            {
                bool visited{};
                Track::find(session, Track::FindParameters{}, [&](const Track&) { visited = true; });
                EXPECT_FALSE(visited);
            }
        }

        ScopedTrack track{ session };

        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_EQ(Track::find(session, Track::FindParameters{}).size(), 1);
            EXPECT_EQ(Track::getCount(session), 1);
            EXPECT_TRUE(Track::exists(session, track.getId()));
            auto myTrack{ Track::find(session, track.getId()) };
            ASSERT_TRUE(myTrack);
            EXPECT_EQ(myTrack->getId(), track.getId());

            {
                bool visited{};
                Track::find(session, Track::FindParameters{}, [&](const Track& t) {
                    visited = true;
                    EXPECT_EQ(t.getId(), track.getId());
                });
                EXPECT_TRUE(visited);
            }
        }
    }

    TEST_F(DatabaseFixture, Track_findByRangedIdBased)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };
        ScopedMediaLibrary library{ session, "MyLibrary", "/root" };
        ScopedMediaLibrary otherLibrary{ session, "OtherLibrary", "/otherRoot" };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack2{ track2.get() };
            updatedTrack2->setMediaLibrary(library.getId());
            Track::update(session, *updatedTrack2);
        }

        {
            auto transaction{ session.createReadTransaction() };

            TrackId lastRetrievedTrackId;
            std::vector<Track> visitedTracks;
            Track::find(session, lastRetrievedTrackId, 10, [&](const Track& track) {
                visitedTracks.push_back(track);
            });
            ASSERT_EQ(visitedTracks.size(), 3);
            EXPECT_EQ(visitedTracks[0].getId(), track1.getId());
            EXPECT_EQ(visitedTracks[1].getId(), track2.getId());
            EXPECT_EQ(visitedTracks[2].getId(), track3.getId());
            EXPECT_EQ(lastRetrievedTrackId, track3.getId());
        }

        {
            auto transaction{ session.createReadTransaction() };

            TrackId lastRetrievedTrackId{ track1.getId() };
            std::vector<Track> visitedTracks;
            Track::find(session, lastRetrievedTrackId, 1, [&](const Track& track) {
                visitedTracks.push_back(track);
            });
            ASSERT_EQ(visitedTracks.size(), 1);
            EXPECT_EQ(visitedTracks[0].getId(), track2.getId());
            EXPECT_EQ(lastRetrievedTrackId, track2.getId());
        }

        {
            auto transaction{ session.createReadTransaction() };

            TrackId lastRetrievedTrackId{ track1.getId() };
            std::vector<Track> visitedTracks;
            Track::find(session, lastRetrievedTrackId, 0, [&](const Track& track) {
                visitedTracks.push_back(track);
            });
            ASSERT_EQ(visitedTracks.size(), 0);
            EXPECT_EQ(lastRetrievedTrackId, track1.getId());
        }

        {
            auto transaction{ session.createReadTransaction() };

            TrackId lastRetrievedTrackId{};
            std::vector<Track> visitedTracks;
            Track::find(
                session, lastRetrievedTrackId, 10, [&](const Track& track) {
                    visitedTracks.push_back(track);
                },
                otherLibrary.getId());
            ASSERT_EQ(visitedTracks.size(), 0);
            EXPECT_EQ(lastRetrievedTrackId, TrackId{});
        }

        {
            auto transaction{ session.createReadTransaction() };

            TrackId lastRetrievedTrackId{};
            std::vector<Track> visitedTracks;
            Track::find(
                session, lastRetrievedTrackId, 10, [&](const Track& track) {
                    visitedTracks.push_back(track);
                },
                library.getId());
            ASSERT_EQ(visitedTracks.size(), 1);
            EXPECT_EQ(visitedTracks[0].getId(), track2.getId());
            EXPECT_EQ(lastRetrievedTrackId, track2.getId());
        }
    }

    TEST_F(DatabaseFixture, Track_findNextIdRange)
    {
        {
            auto transaction{ session.createReadTransaction() };

            auto range{ Track::findNextIdRange(session, TrackId{}, 0) };
            EXPECT_FALSE(range.isValid());
            EXPECT_EQ(range.first, TrackId{});
            EXPECT_EQ(range.last, TrackId{});

            range = Track::findNextIdRange(session, TrackId{}, 100);
            EXPECT_FALSE(range.isValid());
            EXPECT_EQ(range.first, TrackId{});
            EXPECT_EQ(range.last, TrackId{});
        }

        ScopedTrack track1{ session };
        {
            auto transaction{ session.createReadTransaction() };

            auto range{ Track::findNextIdRange(session, TrackId{}, 0) };
            EXPECT_FALSE(range.isValid());
            EXPECT_EQ(range.first, TrackId{});
            EXPECT_EQ(range.last, TrackId{});

            range = Track::findNextIdRange(session, TrackId{}, 1);
            EXPECT_TRUE(range.isValid());
            EXPECT_EQ(range.first, track1.getId());
            EXPECT_EQ(range.last, track1.getId());

            range = Track::findNextIdRange(session, range.last, 1);
            EXPECT_FALSE(range.isValid());
            EXPECT_EQ(range.first, TrackId{});
            EXPECT_EQ(range.last, TrackId{});

            range = Track::findNextIdRange(session, TrackId{}, 100);
            EXPECT_TRUE(range.isValid());
            EXPECT_EQ(range.first, track1.getId());
            EXPECT_EQ(range.last, track1.getId());
        }

        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createReadTransaction() };

            auto range{ Track::findNextIdRange(session, TrackId{}, 2) };
            EXPECT_TRUE(range.isValid());
            EXPECT_EQ(range.first, track1.getId());
            EXPECT_EQ(range.last, track2.getId());

            range = Track::findNextIdRange(session, track2.getId(), 2);
            EXPECT_TRUE(range.isValid());
            EXPECT_EQ(range.first, track3.getId());
            EXPECT_EQ(range.last, track3.getId());
        }
    }

    TEST_F(DatabaseFixture, Track_findByRange)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createReadTransaction() };

            std::size_t count{};
            Track::find(session, IdRange<TrackId>{ .first = track1.getId(), .last = track1.getId() }, [&](const db::Track& track) {
                count++;
                EXPECT_EQ(track.getId(), track1.getId());
            });
            EXPECT_EQ(count, 1);
        }

        {
            auto transaction{ session.createReadTransaction() };

            std::size_t count{};
            Track::find(session, IdRange<TrackId>{ .first = track1.getId(), .last = track3.getId() }, [&](const db::Track&) {
                count++;
            });
            EXPECT_EQ(count, 3);
        }
    }

    TEST_F(DatabaseFixture, Track_findByCodec)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack1{ track1.get() };
            updatedTrack1->setCodec(core::media::Codec::MP3);
            Track::update(session, *updatedTrack1);
            std::optional<Track> updatedTrack2{ track2.get() };
            updatedTrack2->setCodec(core::media::Codec::FLAC);
            Track::update(session, *updatedTrack2);
        }

        {
            auto transaction{ session.createReadTransaction() };

            Track::FindParameters params;
            params.setFilter(FilterExpr::equal(core::media::Codec::FLAC));

            const auto tracks{ Track::find(session, params) };
            ASSERT_EQ(tracks.size(), 1);
            EXPECT_EQ(tracks[0].getId(), track2.getId());
        }
    }

    TEST_F(DatabaseFixture, Track_MediaLibrary)
    {
        ScopedTrack track{ session };
        ScopedMediaLibrary library{ session, "MyLibrary", "/root" };
        ScopedMediaLibrary otherLibrary{ session, "OtherLibrary", "/otherRoot" };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_TRUE(MediaLibrary::isEmpty(session, library.getId()));
            EXPECT_TRUE(MediaLibrary::isEmpty(session, otherLibrary.getId()));
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setMediaLibrary(library.getId());
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_FALSE(MediaLibrary::isEmpty(session, library.getId()));
            EXPECT_TRUE(MediaLibrary::isEmpty(session, otherLibrary.getId()));
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(library->getId()))) };
            ASSERT_EQ(tracks.size(), 1);
            EXPECT_EQ(tracks.front(), track.getId());
        }
        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(otherLibrary->getId()))) };
            EXPECT_EQ(tracks.size(), 0);
        }
    }

    TEST_F(DatabaseFixture, Track_noMediaLibrary)
    {
        ScopedTrack track{ session };
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_FALSE(track->getMediaLibraryId().isValid());
        }
    }

    TEST_F(DatabaseFixture, TrackNotExists)
    {
        auto transaction{ session.createReadTransaction() };

        EXPECT_FALSE(Track::exists(session, TrackId{ 42 }));
        EXPECT_FALSE(Track::find(session, TrackId{ 42 }));
        EXPECT_EQ(Track::find(session, Track::FindParameters{}).size(), 0);
        {
            auto track{ Track::find(session, TrackId{ 42 }) };
            EXPECT_TRUE(!track);
            EXPECT_FALSE(track);
        }
    }

    TEST_F(DatabaseFixture, MultipleTracks)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };

        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_TRUE(track1.getId() != track2.getId());
        }
    }

    TEST_F(DatabaseFixture, MultipleTracksSearchByFilter)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };
        ScopedTrack track4{ session };
        ScopedTrack track5{ session };
        ScopedTrack track6{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack1{ track1.get() };
            updatedTrack1->setName("MyTrack");
            Track::update(session, *updatedTrack1);
            std::optional<Track> updatedTrack2{ track2.get() };
            updatedTrack2->setName("MyTrack%");
            Track::update(session, *updatedTrack2);
            std::optional<Track> updatedTrack3{ track3.get() };
            updatedTrack3->setName("MyTrack%Foo");
            Track::update(session, *updatedTrack3);
            std::optional<Track> updatedTrack4{ track4.get() };
            updatedTrack4->setName("%MyTrack");
            Track::update(session, *updatedTrack4);
            std::optional<Track> updatedTrack5{ track5.get() };
            updatedTrack5->setName("Foo%MyTrack");
            Track::update(session, *updatedTrack5);
            std::optional<Track> updatedTrack6{ track6.get() };
            updatedTrack6->setName("M_Track");
            Track::update(session, *updatedTrack6);
        }

        {
            auto transaction{ session.createReadTransaction() };

            {
                const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ "Track" })) };
                EXPECT_EQ(tracks.size(), 6);
            }
            {
                const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ "MyTrack" })) };
                EXPECT_EQ(tracks.size(), 5);
                EXPECT_TRUE(std::none_of(std::cbegin(tracks), std::cend(tracks), [&](const TrackId trackId) { return trackId == track6.getId(); }));
            }
            {
                const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ "MyTrack%" })) };
                ASSERT_EQ(tracks.size(), 2);
                EXPECT_EQ(tracks[0], track2.getId());
                EXPECT_EQ(tracks[1], track3.getId());
            }
            {
                const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ "%MyTrack" })) };
                ASSERT_EQ(tracks.size(), 2);
                EXPECT_EQ(tracks[0], track4.getId());
                EXPECT_EQ(tracks[1], track5.getId());
            }
        }
    }

    TEST_F(DatabaseFixture, Track_sortKeywordRelevance)
    {
        ScopedTrack trackContains{ session };
        ScopedTrack trackName{ session };

        {
            auto transaction{ session.createWriteTransaction() };

            std::optional<Track> updatedTrackContains{ trackContains.get() };
            updatedTrackContains->setName("Glove");
            Track::update(session, *updatedTrackContains);
            std::optional<Track> updatedTrackName{ trackName.get() };
            updatedTrackName->setName("Love Me Do");
            Track::update(session, *updatedTrackName);
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ "love" }).setSortMethod(TrackSortMethod::KeywordRelevance)) };
            ASSERT_EQ(tracks.size(), 2);
            EXPECT_EQ(tracks[0], trackName.getId());
            EXPECT_EQ(tracks[1], trackContains.getId());
        }
    }

    TEST_F(DatabaseFixture, MultipleTracksSearchByFilterWithBackslash)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack1{ track1.get() };
            updatedTrack1->setName(R"(AC\DC)");
            Track::update(session, *updatedTrack1);
            std::optional<Track> updatedTrack2{ track2.get() };
            updatedTrack2->setName("ACDC");
            Track::update(session, *updatedTrack2);
            std::optional<Track> updatedTrack3{ track3.get() };
            updatedTrack3->setName(R"(MyTrack\)");
            Track::update(session, *updatedTrack3);
        }

        {
            auto transaction{ session.createReadTransaction() };

            {
                const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ R"(AC\DC)" })) };
                ASSERT_EQ(tracks.size(), 1);
                EXPECT_EQ(tracks[0], track1.getId());
            }
            {
                const auto tracks{ Track::findIds(session, Track::FindParameters{}.setKeywords({ R"(MyTrack\)" })) };
                ASSERT_EQ(tracks.size(), 1);
                EXPECT_EQ(tracks[0], track3.getId());
            }
        }
    }

    TEST_F(DatabaseFixture, Track_date)
    {
        ScopedTrack track{ session };
        const core::PartialDateTime date{ 1995, 5, 5 };
        const core::PartialDateTime originalDate{ 1994, 2, 2 };
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getYear(), std::nullopt);
            EXPECT_EQ(track->getOriginalYear(), std::nullopt);
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setDate(date);
            updatedTrack->setOriginalDate(originalDate);
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getYear(), 1995);
            EXPECT_EQ(track->getOriginalYear(), 1994);
            EXPECT_EQ(track->getDate(), date);
            EXPECT_EQ(track->getOriginalDate(), originalDate);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getYear(), date.getYear());
            EXPECT_EQ(track->getOriginalYear(), originalDate.getYear());
        }
    }

    TEST_F(DatabaseFixture, Track_path)
    {
        ScopedTrack track{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setAbsoluteFilePath("/root/foo/file.path");
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getAbsoluteFilePath(), "/root/foo/file.path");
        }
    }

    TEST_F(DatabaseFixture, Track_audioProperties)
    {
        ScopedTrack track{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setBitrate(128000);
            updatedTrack->setBitsPerSample(16);
            updatedTrack->setDuration(std::chrono::minutes{ 3 });
            updatedTrack->setChannelCount(2);
            updatedTrack->setSampleRate(44100);
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getBitrate(), 128000);
            EXPECT_EQ(track->getBitsPerSample(), 16);
            EXPECT_EQ(track->getDuration(), std::chrono::minutes{ 3 });
            EXPECT_EQ(track->getChannelCount(), 2);
            EXPECT_EQ(track->getSampleRate(), 44100);
        }
    }

    TEST_F(DatabaseFixture, Track_unknownBitrate)
    {
        ScopedTrack track{ session };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getBitrate(), std::nullopt);
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setBitrate(128000);
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setBitrate(std::nullopt);
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getBitrate(), std::nullopt);
        }
    }

    TEST_F(DatabaseFixture, Track_comment)
    {
        ScopedTrack track{ session };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getComment(), "");
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack{ track.get() };
            updatedTrack->setComment("MyComment");
            Track::update(session, *updatedTrack);
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getComment(), "MyComment");
        }
    }

    TEST_F(DatabaseFixture, Track_sortDateAdded)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };
        ScopedTrack track4{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack1{ track1.get() };
            updatedTrack1->setAddedTime(Wt::WDateTime{ Wt::WDate{ 2021, 1, 2 } });
            Track::update(session, *updatedTrack1);
            std::optional<Track> updatedTrack2{ track2.get() };
            updatedTrack2->setAddedTime(Wt::WDateTime{ Wt::WDate{ 2021, 1, 1 } });
            Track::update(session, *updatedTrack2);
            std::optional<Track> updatedTrack4{ track4.get() };
            updatedTrack4->setAddedTime(Wt::WDateTime{ Wt::WDate{ 2021, 1, 2 }, Wt::WTime{ 15, 36, 24 } });
            Track::update(session, *updatedTrack4);
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setSortMethod(TrackSortMethod::AddedDesc)) };
            ASSERT_EQ(tracks.size(), 4);
            EXPECT_EQ(tracks[0], track4.getId());
            EXPECT_EQ(tracks[1], track1.getId());
            EXPECT_EQ(tracks[2], track2.getId());
            EXPECT_EQ(tracks[3], track3.getId());
        }
    }

    TEST_F(DatabaseFixture, Track_sortLastWritten)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };
        ScopedTrack track4{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> updatedTrack1{ track1.get() };
            updatedTrack1->setLastWriteTime(Wt::WDateTime{ Wt::WDate{ 2021, 1, 2 } });
            Track::update(session, *updatedTrack1);
            std::optional<Track> updatedTrack2{ track2.get() };
            updatedTrack2->setLastWriteTime(Wt::WDateTime{ Wt::WDate{ 2021, 1, 1 } });
            Track::update(session, *updatedTrack2);
            std::optional<Track> updatedTrack4{ track4.get() };
            updatedTrack4->setLastWriteTime(Wt::WDateTime{ Wt::WDate{ 2021, 1, 2 }, Wt::WTime{ 15, 36, 24 } });
            Track::update(session, *updatedTrack4);
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setSortMethod(TrackSortMethod::LastWrittenDesc)) };
            ASSERT_EQ(tracks.size(), 4);
            EXPECT_EQ(tracks[0], track4.getId());
            EXPECT_EQ(tracks[1], track1.getId());
            EXPECT_EQ(tracks[2], track2.getId());
            EXPECT_EQ(tracks[3], track3.getId());
        }
    }

    TEST_F(DatabaseFixture, Track_updateArtworks)
    {
        ScopedTrack track{ session };
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_FALSE(track->getPreferredArtworkId().isValid());
            EXPECT_FALSE(track->getPreferredMediaArtworkId().isValid());
        }

        ScopedImage image1{ session, "/image1.jpg" };
        ScopedArtwork artwork1{ session, image1.getId() };
        ScopedImage image2{ session, "/image2.jpg" };
        ScopedArtwork artwork2{ session, image2.getId() };

        {
            auto transaction{ session.createWriteTransaction() };
            Track::updatePreferredArtwork(session, track->getId(), artwork1->getId());
            Track::updatePreferredMediaArtwork(session, track->getId(), artwork2->getId());
        }
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(track->getPreferredArtworkId(), artwork1->getId());
            EXPECT_EQ(track->getPreferredMediaArtworkId(), artwork2->getId());
        }

        {
            auto transaction{ session.createWriteTransaction() };
            Track::updatePreferredArtwork(session, track->getId(), ArtworkId{});
            Track::updatePreferredMediaArtwork(session, track->getId(), ArtworkId{});
        }
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_FALSE(track->getPreferredArtworkId().isValid());
            EXPECT_FALSE(track->getPreferredMediaArtworkId().isValid());
        }
    }

    TEST_F(DatabaseFixture, Track_countByArtist_linkedSeveralTimes)
    {
        ScopedTrack track{ session };
        ScopedArtist artist{ session, "MyArtist" };

        {
            auto transaction{ session.createWriteTransaction() };

            TrackArtistLink::create(session, track.getId(), artist.getId(), TrackArtistLinkType::Artist);
            TrackArtistLink::create(session, track.getId(), artist.getId(), TrackArtistLinkType::Composer);
        }

        {
            auto transaction{ session.createReadTransaction() };

            const Track::FindParameters params{ Track::FindParameters{}.setArtist(artist.getId()) };
            EXPECT_EQ(Track::findIds(session, params).size(), 1);
            EXPECT_EQ(Track::getCount(session, params), 1);
        }
    }

    TEST_F(DatabaseFixture, Track_findByArtistName)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedArtist artist{ session, "Bjork" };

        {
            auto transaction{ session.createWriteTransaction() };

            Track updatedTrack{ *track1.get() };
            updatedTrack.setArtistDisplayName("BJORK feat. Someone");
            Track::update(session, updatedTrack);

            TrackArtistLink link1{ TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Artist) };
            link1.setArtistName("BJORK");
            TrackArtistLink::update(session, link1);

            TrackArtistLink link2{ TrackArtistLink::create(session, track2.getId(), artist.getId(), TrackArtistLinkType::Artist) };
            link2.setArtistName("Björk");
            TrackArtistLink::update(session, link2);
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto findTracks{ [&](std::string_view artistName) { return Track::findIds(session, Track::FindParameters{}.setArtistName(artistName)); } };
            EXPECT_EQ(findTracks("BJORK feat. Someone"), std::vector{ track1.getId() });
            EXPECT_EQ(findTracks("BJORK"), std::vector{ track1.getId() });
            EXPECT_EQ(findTracks("Björk"), std::vector{ track2.getId() });
            EXPECT_EQ(findTracks("Bjork"), (std::vector{ track1.getId(), track2.getId() }));
            EXPECT_TRUE(findTracks("bjork").empty());
        }
    }

    TEST_F(DatabaseFixture, Track_combinedTagFilters)
    {
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedGenre genre{ session, "Rock" };
        ScopedMood mood{ session, "Energetic" };
        ScopedGrouping grouping{ session, "Compilation" };
        ScopedLanguage language{ session, "eng" };

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setGenres(session, track1.getId(), std::array{ genre.getId() });
            Track::setMoods(session, track1.getId(), std::array{ mood.getId() });
            Track::setGroupings(session, track1.getId(), std::array{ grouping.getId() });
            Track::setLanguages(session, track1.getId(), std::array{ language.getId() });
            Track::setGenres(session, track2.getId(), std::array{ genre.getId() });
            Track::setMoods(session, track2.getId(), std::array{ mood.getId() });
            Track::setGroupings(session, track2.getId(), std::array{ grouping.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto results{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::And({ FilterExpr::equal(genre.getId()), FilterExpr::equal(mood.getId()), FilterExpr::equal(grouping.getId()), FilterExpr::equal(language.getId()) }))) };
            ASSERT_EQ(results.size(), 1);
            EXPECT_EQ(results.front(), track1.getId());
        }
    }

    TEST_F(DatabaseFixture, Track_genreSource)
    {
        ScopedTrack taggedTrack{ session };
        ScopedTrack untaggedTrack{ session };
        ScopedTrack musicnnTrack{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<Track> track{ taggedTrack.get() };
            track->setGenreSource(GenreSource::FileTags);
            Track::update(session, *track);

            track = musicnnTrack.get();
            track->setGenreSource(GenreSource::MusicNN);
            Track::update(session, *track);
        }

        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_EQ(Track::findIds(session, Track::FindParameters{}.setGenreSources({ GenreSource::MusicNN })), std::vector{ musicnnTrack.getId() });
            EXPECT_EQ(Track::findIds(session, Track::FindParameters{}.setGenreSources({ GenreSource::None, GenreSource::MusicNN }).setSortMethod(TrackSortMethod::Id)), (std::vector{ untaggedTrack.getId(), musicnnTrack.getId() }));
        }
    }

    TEST_F(DatabaseFixture, Track_hasLyricsWorkMovement)
    {
        ScopedTrack track{ session };
        ScopedWork work{ session, "MyWork", std::nullopt };
        ScopedTrackLyrics lyrics{ session };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_FALSE(Track::hasLyrics(session, track.getId()));
            EXPECT_FALSE(Track::hasWork(session, track.getId()));
            EXPECT_FALSE(Track::hasMovement(session, track.getId()));
        }

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<TrackLyrics> updatedLyrics{ lyrics.get() };
            updatedLyrics->setTrack(track.getId());
            TrackLyrics::update(session, *updatedLyrics);
            Track::setWorks(session, track.getId(), std::array{ work.getId() });
            Movement::create(session, "Allegro", std::nullopt, std::nullopt, track.getId());
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_TRUE(Track::hasLyrics(session, track.getId()));
            EXPECT_TRUE(Track::hasWork(session, track.getId()));
            EXPECT_TRUE(Track::hasMovement(session, track.getId()));
        }
    }
} // namespace lms::db::tests