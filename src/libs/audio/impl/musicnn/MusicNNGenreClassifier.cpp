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

#include "MusicNNGenreClassifier.hpp"

#include <algorithm>
#include <array>
#include <functional>

namespace lms::audio::musicnn
{
    namespace
    {
        struct Tag
        {
            std::string_view name;
            std::string_view genre; // empty if not a genre
        };

        // Tags of the Million Song Dataset model, in the order of its output
        constexpr auto tags{ std::to_array<Tag>({
            { .name = "rock", .genre = "Rock" },
            { .name = "pop", .genre = "Pop" },
            { .name = "alternative", .genre = "Alternative" },
            { .name = "indie", .genre = "Indie" },
            { .name = "electronic", .genre = "Electronic" },
            { .name = "female vocalists", .genre = "" },
            { .name = "dance", .genre = "Dance" },
            { .name = "00s", .genre = "" },
            { .name = "alternative rock", .genre = "Alternative Rock" },
            { .name = "jazz", .genre = "Jazz" },
            { .name = "beautiful", .genre = "" },
            { .name = "metal", .genre = "Metal" },
            { .name = "chillout", .genre = "Chillout" },
            { .name = "male vocalists", .genre = "" },
            { .name = "classic rock", .genre = "Classic Rock" },
            { .name = "soul", .genre = "Soul" },
            { .name = "indie rock", .genre = "Indie Rock" },
            { .name = "Mellow", .genre = "" },
            { .name = "electronica", .genre = "Electronica" },
            { .name = "80s", .genre = "" },
            { .name = "folk", .genre = "Folk" },
            { .name = "90s", .genre = "" },
            { .name = "chill", .genre = "" },
            { .name = "instrumental", .genre = "" },
            { .name = "punk", .genre = "Punk" },
            { .name = "oldies", .genre = "" },
            { .name = "blues", .genre = "Blues" },
            { .name = "hard rock", .genre = "Hard Rock" },
            { .name = "ambient", .genre = "Ambient" },
            { .name = "acoustic", .genre = "" },
            { .name = "experimental", .genre = "Experimental" },
            { .name = "female vocalist", .genre = "" },
            { .name = "guitar", .genre = "" },
            { .name = "Hip-Hop", .genre = "Hip-Hop" },
            { .name = "70s", .genre = "" },
            { .name = "party", .genre = "" },
            { .name = "country", .genre = "Country" },
            { .name = "easy listening", .genre = "Easy Listening" },
            { .name = "sexy", .genre = "" },
            { .name = "catchy", .genre = "" },
            { .name = "funk", .genre = "Funk" },
            { .name = "electro", .genre = "Electro" },
            { .name = "heavy metal", .genre = "Heavy Metal" },
            { .name = "Progressive rock", .genre = "Progressive Rock" },
            { .name = "60s", .genre = "" },
            { .name = "rnb", .genre = "R&B" },
            { .name = "indie pop", .genre = "Indie Pop" },
            { .name = "sad", .genre = "" },
            { .name = "House", .genre = "House" },
            { .name = "happy", .genre = "" },
        }) };
        static_assert(tags.size() == MusicNNModel::tagCount);

        struct ScoredTag
        {
            const Tag* tag{};
            float score{};
        };

        std::array<ScoredTag, tags.size()> computeSortedTags(const MusicNNModel& model, const TrackMusicNNEmbeddings& embeddings)
        {
            const std::array<float, tags.size()> scores{ model.computeTagScores(embeddings.mean.values) };

            std::array<ScoredTag, tags.size()> res;
            for (std::size_t i{}; i < tags.size(); ++i)
                res[i] = ScoredTag{ .tag = &tags[i], .score = scores[i] };
            std::ranges::stable_sort(res, std::ranges::greater{}, &ScoredTag::score);

            return res;
        }
    } // namespace

    MusicNNGenreClassifier::MusicNNGenreClassifier(const std::filesystem::path& modelPath)
        : _model{ modelPath }
    {
    }

    std::vector<MusicNNTagScore> MusicNNGenreClassifier::computeTagScores(const TrackMusicNNEmbeddings& embeddings) const
    {
        std::vector<MusicNNTagScore> res;
        for (const ScoredTag& scoredTag : computeSortedTags(_model, embeddings))
            res.push_back(MusicNNTagScore{ .tag = scoredTag.tag->name, .score = scoredTag.score });

        return res;
    }

    std::vector<std::string_view> MusicNNGenreClassifier::findGenres(const TrackMusicNNEmbeddings& embeddings, float minScore, std::size_t maxCount) const
    {
        std::vector<std::string_view> genres;
        for (const ScoredTag& scoredTag : computeSortedTags(_model, embeddings))
        {
            if (scoredTag.score < minScore || genres.size() == maxCount)
                break;

            if (!scoredTag.tag->genre.empty())
                genres.push_back(scoredTag.tag->genre);
        }

        return genres;
    }
} // namespace lms::audio::musicnn
