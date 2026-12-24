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

#include <string>
#include <string_view>

#include "database/objects/Types.hpp"

namespace lms::db::detail
{
    // Id of the artist the scanner attaches the name to (NULL if none)
    // name and foldedName are the SQL columns that hold the name
    std::string createMergeTargetIdExpr(std::string_view name, std::string_view foldedName, const ArtistMergeOptions& mergeOptions);
} // namespace lms::db::detail
