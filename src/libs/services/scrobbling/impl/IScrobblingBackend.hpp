/*
 * Copyright (C) 2021 Emeric Poupon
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

#include <chrono>
#include <optional>

#include <Wt/WDateTime.h>

#include "database/objects/TrackId.hpp"
#include "database/objects/UserId.hpp"

#include "services/scrobbling/Listen.hpp"
#include "services/scrobbling/SyncStatus.hpp"

namespace lms::db
{
    class TrackList;
    class User;
} // namespace lms::db

namespace lms::scrobbling
{
    class IScrobblingBackend
    {
    public:
        virtual ~IScrobblingBackend() = default;

        // Listens
        virtual void listenStarted(const Listen& listen) = 0;
        virtual void listenFinished(const TimedListen& listen, std::optional<std::chrono::seconds> duration) = 0;
        virtual void addTimedListen(const TimedListen& listen) = 0;

        virtual bool canBeScrobbled(db::TrackId trackId, std::optional<std::chrono::seconds> duration) const = 0;

        virtual void requestImmediateImport(db::UserId userId, const Wt::WDateTime& since) = 0;
        virtual void requestImmediateExport(db::UserId userId) = 0;
        virtual SyncStatus getSyncStatus(db::UserId userId) const = 0;
    };
} // namespace lms::scrobbling
