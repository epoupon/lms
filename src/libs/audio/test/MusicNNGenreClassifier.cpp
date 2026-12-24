/*
 * Copyright (C) 2026 Emeric Poupon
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

#include <gtest/gtest.h>

#include "audio/IMusicNNGenreClassifier.hpp"

namespace lms::audio::tests
{
    TEST(MusicNNGenreClassifier, noGenreIfNotLikelyEnough)
    {
        const auto classifier{ createMusicNNGenreClassifier(LMS_MUSICNN_DEFAULT_MODEL_PATH) };

        EXPECT_TRUE(classifier->findGenres(TrackMusicNNEmbeddings{}, 1.F, 2).empty());
    }

    TEST(MusicNNGenreClassifier, mostLikelyGenresFirst)
    {
        const auto classifier{ createMusicNNGenreClassifier(LMS_MUSICNN_DEFAULT_MODEL_PATH) };

        const std::vector<std::string_view> genres{ classifier->findGenres(TrackMusicNNEmbeddings{}, 0.F, 3) };
        ASSERT_EQ(genres.size(), 3);
        EXPECT_EQ(classifier->findGenres(TrackMusicNNEmbeddings{}, 0.F, 2), (std::vector{ genres[0], genres[1] }));
    }
} // namespace lms::audio::tests
