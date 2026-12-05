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
#include <optional>

#include <Wt/WDateTime.h>

namespace lms::feedback
{
    // What a backend is doing for a user: the feedbacks it holds are in the database
    struct SyncStatus
    {
        std::optional<Wt::WDateTime> nextRetry; // set while sending waits after a failure

        struct Import
        {
            enum class State
            {
                Running,
                Done,
                Failed,
            };

            State state{ State::Running };
            std::size_t fetchedCount{};
            std::size_t matchedCount{};  // found in the library
            std::size_t importedCount{}; // new or changed, saved in the library
        };
        std::optional<Import> lastImport; // unset if no import ran since startup
    };
} // namespace lms::feedback
