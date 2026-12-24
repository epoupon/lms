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

#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

#include "audio/MusicNNEmbeddings.hpp"

namespace lms::audio
{
    struct MusicNNTagScore
    {
        std::string_view tag;
        float score{}; // between 0 and 1, not a probability
    };

    class IMusicNNGenreClassifier
    {
    public:
        virtual ~IMusicNNGenreClassifier() = default;

        // All the tags known by the model, genres or not. Highest scores first
        [[nodiscard]] virtual std::vector<MusicNNTagScore> computeTagScores(const TrackMusicNNEmbeddings& embeddings) const = 0;

        // Highest scores first, may be empty
        [[nodiscard]] virtual std::vector<std::string_view> findGenres(const TrackMusicNNEmbeddings& embeddings, float minScore, std::size_t maxCount) const = 0;
    };

    std::unique_ptr<IMusicNNGenreClassifier> createMusicNNGenreClassifier(const std::filesystem::path& modelPath);
} // namespace lms::audio
