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

#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "database/Types.hpp"
#include "database/objects/TrackFeedbackBackendSyncId.hpp"
#include "database/objects/TrackFeedbackId.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/UserId.hpp"
#include "database/objects/detail/Object.hpp"

namespace lms::db
{
    class ISession;
    class TrackFeedback;

    // Tracks the delivery of a single TrackFeedback to a given external feedback backend.
    class TrackFeedbackBackendSync : public detail::Object<TrackFeedbackBackendSync, TrackFeedbackBackendSyncId>
    {
    public:
        static TrackFeedbackBackendSync create(ISession& session, TrackFeedbackId trackFeedback, FeedbackBackend backend);
        static void destroy(ISession& session, std::span<const TrackFeedbackBackendSyncId> ids);

        struct FindParameters
        {
            UserId user;
            std::optional<FeedbackBackend> backend;
            std::optional<SyncState> syncState;
            std::optional<Range> range;

            FindParameters& setUser(UserId _user)
            {
                user = _user;
                return *this;
            }
            FindParameters& setBackend(FeedbackBackend _backend)
            {
                backend = _backend;
                return *this;
            }
            FindParameters& setSyncState(SyncState _syncState)
            {
                syncState = _syncState;
                return *this;
            }
            FindParameters& setRange(std::optional<Range> _range)
            {
                range = _range;
                return *this;
            }
        };

        static std::size_t getCount(ISession& session);
        static std::size_t getCount(ISession& session, const FindParameters& params);
        static std::optional<TrackFeedbackBackendSync> find(ISession& session, TrackFeedbackBackendSyncId id);
        static std::optional<TrackFeedbackBackendSync> find(ISession& session, TrackFeedbackId trackFeedbackId, FeedbackBackend backend);
        static std::vector<TrackFeedbackBackendSyncId> findIds(ISession& session, const FindParameters& params);
        static void find(ISession& session, const FindParameters& params, const std::function<void(const TrackFeedbackBackendSync&)>& func);

        static void update(ISession& session, const TrackFeedbackBackendSync& trackFeedbackBackendSync);

        TrackFeedbackId getTrackFeedbackId() const { return _trackFeedbackId; }
        FeedbackBackend getBackend() const { return _backend; }
        SyncState getSyncState() const { return _syncState; }

        void setSyncState(SyncState state) { _syncState = state; }

    protected:
        TrackFeedbackBackendSync() = default;
        explicit TrackFeedbackBackendSync(FeedbackBackend backend);

        FeedbackBackend _backend;
        SyncState _syncState{ SyncState::PendingAdd };
        TrackFeedbackId _trackFeedbackId;
    };
} // namespace lms::db
