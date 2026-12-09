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

namespace lms::scrobbling
{
    // What a backend is doing for a user: the listens it holds are in the database
    struct SyncStatus
    {
        struct Failure
        {
            enum class Reason
            {
                ServerUnreachable, // no reply
                AccessRefused,     // credentials refused
                ServerError,       // any other HTTP error status
                UnexpectedReply,   // a reply that cannot be understood
                DailyLimitReached, // Last.fm takes no more scrobbles today
            };

            Reason reason;
            std::optional<int> httpStatus; // unset if no reply was received

            static Failure fromHttpStatus(std::optional<int> httpStatus)
            {
                if (!httpStatus)
                    return Failure{ .reason = Reason::ServerUnreachable, .httpStatus = std::nullopt };
                if (*httpStatus == 401 || *httpStatus == 403)
                    return Failure{ .reason = Reason::AccessRefused, .httpStatus = httpStatus };
                return Failure{ .reason = Reason::ServerError, .httpStatus = httpStatus };
            }
        };

        struct Retry
        {
            Failure failure;        // why the last send failed
            Wt::WDateTime dateTime; // when sending starts again
        };
        std::optional<Retry> retry; // set while sending waits after a failure

        struct Import
        {
            enum class State
            {
                Running,
                Done,
                Failed,
            };

            State state{ State::Running };
            Wt::WDateTime reachedDateTime;  // oldest listen fetched so far by a running import, invalid otherwise
            std::size_t importedCount{};    // listens created in the library, not those already there
            std::optional<Failure> failure; // set if the import failed
        };
        std::optional<Import> lastImport; // unset if the backend cannot import or no import ran since startup
    };
} // namespace lms::scrobbling
