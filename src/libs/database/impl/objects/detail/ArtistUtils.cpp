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

#include "ArtistUtils.hpp"

namespace lms::db::detail
{
    std::string createMergeTargetIdExpr(std::string_view name, std::string_view foldedName, const ArtistMergeOptions& mergeOptions)
    {
        const std::string sameName{ "a_m.name = " + std::string{ name } };
        const std::string sameFoldedName{ "a_m.folded_name = " + std::string{ foldedName } };

        // Several artists without an MBID can match: always use the oldest one
        const std::string artistWithoutMBID{ "(SELECT MIN(a_m.id) FROM artist a_m WHERE " + (mergeOptions.allowFoldedArtistNameMerge ? sameFoldedName : sameName) + " AND a_m.mbid IS NULL)" };
        if (!mergeOptions.allowMBIDArtistMerge)
            return artistWithoutMBID;

        const auto onlyArtistWithMBID{ [](const std::string& condition) {
            return "(SELECT CASE WHEN COUNT(*) = 1 THEN MIN(a_m.id) END FROM artist a_m WHERE " + condition + " AND a_m.mbid IS NOT NULL)";
        } };

        // The exact name goes first: artists with different MBIDs may have names that only differ by case, accents, etc.
        std::string expr{ "COALESCE(" + onlyArtistWithMBID(sameName) };
        if (mergeOptions.allowFoldedArtistNameMerge)
            expr += ", " + onlyArtistWithMBID(sameFoldedName);
        expr += ", " + artistWithoutMBID + ")";

        return expr;
    }
} // namespace lms::db::detail
