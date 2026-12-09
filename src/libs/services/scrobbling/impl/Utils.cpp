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

#include "Utils.hpp"

#include <cassert>

namespace lms::scrobbling::utils
{
    std::string toString(const SyncStatus::Failure& failure)
    {
        std::string res;
        switch (failure.reason)
        {
        case SyncStatus::Failure::Reason::ServerUnreachable:
            res = "server unreachable";
            break;
        case SyncStatus::Failure::Reason::AccessRefused:
            res = "access refused";
            break;
        case SyncStatus::Failure::Reason::ServerError:
            assert(failure.httpStatus);
            res = "server error " + std::to_string(*failure.httpStatus);
            break;
        case SyncStatus::Failure::Reason::UnexpectedReply:
            res = "unexpected reply";
            break;
        case SyncStatus::Failure::Reason::DailyLimitReached:
            res = "daily limit reached";
            break;
        }

        return res;
    }
} // namespace lms::scrobbling::utils
