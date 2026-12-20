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
    using ScopedLanguage = ScopedEntity<db::Language>;

    TEST_F(DatabaseFixture, Language_create)
    {
        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Language::getCount(session), 0);
        }

        ScopedLanguage language{ session, "eng" };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Language::getCount(session), 1);

            const std::optional<Language> found{ Language::find(session, language.getId()) };
            ASSERT_TRUE(found);
            EXPECT_EQ(found->getName(), "eng");
        }
    }

    TEST_F(DatabaseFixture, Language_findByName)
    {
        ScopedLanguage language{ session, "fra" };

        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_TRUE(Language::findByFoldedName(session, "fra"));
            EXPECT_TRUE(Language::findByFoldedName(session, "FRA"));
            EXPECT_FALSE(Language::findByFoldedName(session, ""));
            EXPECT_FALSE(Language::findByFoldedName(session, "fr"));
        }
    }

    TEST_F(DatabaseFixture, Language_orphan)
    {
        ScopedLanguage language{ session, "jpn" };

        {
            auto transaction{ session.createReadTransaction() };
            const auto orphans{ Language::findOrphanIds(session) };
            ASSERT_EQ(orphans.size(), 1);
            EXPECT_EQ(orphans.front(), language.getId());
        }
    }

    TEST_F(DatabaseFixture, Language_singleTrack)
    {
        ScopedTrack track{ session };
        ScopedLanguage language1{ session, "eng" };
        ScopedLanguage language2{ session, "spa" };

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Language::findOrphanIds(session).size(), 2);
            EXPECT_EQ(Language::findIds(session, Language::FindParameters{}.setTrack(track.getId())).size(), 0);
        }

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setLanguages(session, track.getId(), std::array{ language1.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };

            const auto languages{ Language::findIds(session, Language::FindParameters{}.setTrack(track.getId())) };
            ASSERT_EQ(languages.size(), 1);
            EXPECT_EQ(languages.front(), language1.getId());

            const auto orphans{ Language::findOrphanIds(session) };
            ASSERT_EQ(orphans.size(), 1);
            EXPECT_EQ(orphans.front(), language2.getId());
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(language1.getId()))) };
            ASSERT_EQ(tracks.size(), 1);
            EXPECT_EQ(tracks.front(), track.getId());

            const auto tracks2{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(language2.getId()))) };
            EXPECT_EQ(tracks2.size(), 0);
        }
    }

    TEST_F(DatabaseFixture, Language_multipleLanguagesOnTrack)
    {
        ScopedTrack track{ session };
        ScopedLanguage language1{ session, "eng" };
        ScopedLanguage language2{ session, "fra" };

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setLanguages(session, track.getId(), std::array{ language1.getId(), language2.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };
            EXPECT_EQ(Language::findOrphanIds(session).size(), 0);

            const auto trackLanguages{ Language::findIds(session, Language::FindParameters{}.setTrack(track.getId())) };
            EXPECT_EQ(trackLanguages.size(), 2);
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto tracks{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(language1.getId()))) };
            ASSERT_EQ(tracks.size(), 1);
            EXPECT_EQ(tracks.front(), track.getId());

            const auto tracks2{ Track::findIds(session, Track::FindParameters{}.setFilter(FilterExpr::equal(language2.getId()))) };
            ASSERT_EQ(tracks2.size(), 1);
            EXPECT_EQ(tracks2.front(), track.getId());
        }
    }

    TEST_F(DatabaseFixture, Language_sortByName)
    {
        ScopedLanguage l1{ session, "zho" };
        ScopedLanguage l2{ session, "ara" };
        ScopedLanguage l3{ session, "por" };

        {
            auto transaction{ session.createReadTransaction() };
            const auto languages{ Language::findIds(session, Language::FindParameters{}.setSortMethod(LanguageSortMethod::Name)) };
            ASSERT_EQ(languages.size(), 3);
            EXPECT_EQ(languages[0], l2.getId());
            EXPECT_EQ(languages[1], l3.getId());
            EXPECT_EQ(languages[2], l1.getId());
        }
    }

    TEST_F(DatabaseFixture, Language_sortByTrackCount)
    {
        ScopedLanguage l1{ session, "eng" };
        ScopedLanguage l2{ session, "fra" };
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            Track::setLanguages(session, track1.getId(), std::array{ l1.getId() });
            Track::setLanguages(session, track2.getId(), std::array{ l1.getId() });
            Track::setLanguages(session, track3.getId(), std::array{ l2.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto languages{ Language::findIds(session, Language::FindParameters{}.setSortMethod(LanguageSortMethod::TrackCountDesc)) };
            ASSERT_EQ(languages.size(), 2);
            EXPECT_EQ(languages[0], l1.getId());
            EXPECT_EQ(languages[1], l2.getId());
        }
    }

    TEST_F(DatabaseFixture, Language_sortByTrackCount_artist)
    {
        ScopedLanguage l1{ session, "eng" };
        ScopedLanguage l2{ session, "fra" };
        ScopedArtist artist{ session, "MyArtist" };
        ScopedTrack track1{ session };
        ScopedTrack track2{ session };
        ScopedTrack track3{ session };

        {
            auto transaction{ session.createWriteTransaction() };
            // linked three times to the same track: it still is a single track, counted per link l1 would come first
            TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Artist);
            TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Composer);
            TrackArtistLink::create(session, track1.getId(), artist.getId(), TrackArtistLinkType::Lyricist);
            TrackArtistLink::create(session, track2.getId(), artist.getId(), TrackArtistLinkType::Artist);
            TrackArtistLink::create(session, track3.getId(), artist.getId(), TrackArtistLinkType::Artist);
            Track::setLanguages(session, track1.getId(), std::array{ l1.getId() });
            Track::setLanguages(session, track2.getId(), std::array{ l2.getId() });
            Track::setLanguages(session, track3.getId(), std::array{ l2.getId() });
        }

        {
            auto transaction{ session.createReadTransaction() };
            const auto languages{ Language::findIds(session, Language::FindParameters{}.setArtist(artist.getId()).setSortMethod(LanguageSortMethod::TrackCountDesc)) };
            ASSERT_EQ(languages.size(), 2);
            EXPECT_EQ(languages[0], l2.getId());
            EXPECT_EQ(languages[1], l1.getId());
        }
    }
} // namespace lms::db::tests
