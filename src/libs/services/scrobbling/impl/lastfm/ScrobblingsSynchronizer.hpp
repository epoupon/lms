/*
 * Copyright (C) 2025 Emeric Poupon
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

#include <optional>
#include <shared_mutex>
#include <unordered_map>

#include <Wt/WDateTime.h>
#include <boost/asio/io_context.hpp>
#include <boost/asio/io_context_strand.hpp>
#include <boost/asio/steady_timer.hpp>

#include "database/objects/ListenBackendSyncId.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/UserId.hpp"

#include "services/scrobbling/Listen.hpp"
#include "services/scrobbling/SyncStatus.hpp"

#include "LastFmUtils.hpp"

namespace lms
{
    namespace core::http
    {
        class IClient;
    }
    namespace db
    {
        class IDb;
    }
} // namespace lms

namespace lms::scrobbling::lastFm
{
    class ScrobblingsSynchronizer
    {
    public:
        ScrobblingsSynchronizer(boost::asio::io_context& ioContext, db::IDb& db, core::http::IClient& client);
        ~ScrobblingsSynchronizer();

        ScrobblingsSynchronizer(const ScrobblingsSynchronizer&) = delete;
        ScrobblingsSynchronizer& operator=(const ScrobblingsSynchronizer&) = delete;

        void enqueListen(const TimedListen& listen);
        void enqueListenNow(const Listen& listen);
        void requestImmediateExport(db::UserId userId);
        SyncStatus getSyncStatus(db::UserId userId) const;

    private:
        bool saveListen(const TimedListen& listen, db::SyncState syncState);
        void dropSync(db::ListenBackendSyncId syncId);
        void markListenSynchronized(db::ListenBackendSyncId syncId);
        // returns false if the scrobble must be sent again later
        bool handleScrobbleResult(db::ListenBackendSyncId syncId, const utils::ScrobbleResult& result);

        void requestExportForEnabledUsers();

        struct ExportState
        {
            ExportState(db::UserId id, boost::asio::io_context& ioContext)
                : userId{ id }
                , retryTimer{ ioContext } {}

            const db::UserId userId;
            bool exporting{}; // sending or waiting to retry
            std::size_t consecutiveFailures{};
            boost::asio::steady_timer retryTimer;
            std::optional<SyncStatus::Retry> retry; // set while waiting to retry
        };
        ExportState& getExportState(db::UserId userId);
        void startExport(ExportState& exportState);
        void sendNextScrobbleBatch(ExportState& exportState);
        void scheduleExportRetry(ExportState& exportState, const SyncStatus::Failure& failure);
        void publishStatus(const ExportState& exportState);

        boost::asio::io_context& _ioContext;
        boost::asio::io_context::strand _strand{ _ioContext };
        db::IDb& _db;
        core::http::IClient& _client;

        std::unordered_map<db::UserId, ExportState> _exportStates; // only accessed in _strand

        // copies of the export states, for readers outside the strand
        mutable std::shared_mutex _statusMutex;
        std::unordered_map<db::UserId, SyncStatus> _statuses;
    };
} // namespace lms::scrobbling::lastFm
