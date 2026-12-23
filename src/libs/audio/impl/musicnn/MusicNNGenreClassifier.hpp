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

#include "audio/IMusicNNGenreClassifier.hpp"

#include "MusicNNModel.hpp"

namespace lms::audio::musicnn
{
    class MusicNNGenreClassifier : public IMusicNNGenreClassifier
    {
    public:
        explicit MusicNNGenreClassifier(const std::filesystem::path& modelPath);
        ~MusicNNGenreClassifier() override = default;

        MusicNNGenreClassifier(const MusicNNGenreClassifier&) = delete;
        MusicNNGenreClassifier& operator=(const MusicNNGenreClassifier&) = delete;

    private:
        [[nodiscard]] std::vector<MusicNNTagScore> computeTagScores(const TrackMusicNNEmbeddings& embeddings) const override;
        [[nodiscard]] std::vector<std::string_view> findGenres(const TrackMusicNNEmbeddings& embeddings, float minScore, std::size_t maxCount) const override;

        const MusicNNModel _model;
    };
} // namespace lms::audio::musicnn
