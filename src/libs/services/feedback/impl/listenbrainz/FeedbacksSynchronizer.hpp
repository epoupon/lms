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

#include <optional>
#include <shared_mutex>
#include <string_view>
#include <unordered_map>

#include <Wt/WDateTime.h>
#include <boost/asio/io_context.hpp>
#include <boost/asio/io_context_strand.hpp>
#include <boost/asio/steady_timer.hpp>

#include "core/LiteralString.hpp"
#include "database/objects/TrackFeedbackId.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/UserId.hpp"
#include "services/feedback/SyncStatus.hpp"

#include "FeedbackTypes.hpp"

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

namespace lms::feedback::listenBrainz
{
    class FeedbacksSynchronizer
    {
    public:
        FeedbacksSynchronizer(boost::asio::io_context& ioContext, db::IDb& db, core::http::IClient& client);
        ~FeedbacksSynchronizer() = default;
        FeedbacksSynchronizer(const FeedbacksSynchronizer&) = delete;
        FeedbacksSynchronizer& operator=(const FeedbacksSynchronizer&) = delete;

        void enqueFeedback(db::TrackFeedbackId id);
        void requestImmediateImport(db::UserId userId);
        void requestImmediateExport(db::UserId userId);
        SyncStatus getSyncStatus(db::UserId userId) const;

    private:
        void onFeedbackSent(db::TrackFeedbackId id, db::FeedbackValue sentValue);
        void dropFeedback(db::TrackFeedbackId id);

        void requestExportForEnabledUsers();

        struct UserContext
        {
            UserContext(db::UserId id, boost::asio::io_context& ioContext)
                : userId{ id }
                , exportState{ ioContext } {}

            ~UserContext() = default;
            UserContext(const UserContext&) = delete;
            UserContext& operator=(const UserContext&) = delete;

            const db::UserId userId;

            // total feedback count on ListenBrainz for this user as of the last complete import: the next import fetches nothing if it did not change
            std::optional<std::size_t> feedbackCount;

            // Import-only bookkeeping, reset at the start of each import cycle.
            struct ImportState
            {
                std::optional<SyncStatus::Import::State> state; // unset until the first import
                std::string listenBrainzToken;                  // the validated one, even if changed since
                std::string listenBrainzUserName;               // need to be resolved first
                std::size_t fetchedFeedbackCount{};
                std::size_t matchedFeedbackCount{};
                std::size_t importedFeedbackCount{};
                std::optional<std::size_t> pendingFeedbackCount; // only committed to feedbackCount once every feedback is fetched
                std::optional<SyncStatus::Failure> failure;      // set if the import failed
            };
            ImportState import;

            struct ExportState
            {
                ExportState(boost::asio::io_context& ioContext)
                    : retryTimer{ ioContext } {}

                bool exporting{}; // sending or waiting to retry
                std::size_t consecutiveFailures{};
                boost::asio::steady_timer retryTimer;
                std::optional<SyncStatus::Retry> retry; // set while waiting to retry
            };
            ExportState exportState;
        };

        UserContext& getUserContext(db::UserId userId);
        void startExport(UserContext& context);
        void sendNextFeedback(UserContext& context);
        void scheduleExportRetry(UserContext& context, const SyncStatus::Failure& failure);
        void publishStatus(const UserContext& context);
        void startImport(UserContext& context);
        void onImportEnded(UserContext& context);
        void onImportFailed(UserContext& context, core::LiteralString failedRequest, const SyncStatus::Failure& failure);
        void enqueValidateToken(UserContext& context);
        void enqueGetFeedbackCount(UserContext& context);
        void enqueGetFeedbacks(UserContext& context);
        [[nodiscard]] std::optional<std::size_t> processGetFeedbacks(std::string_view body, UserContext& context); // fetched feedback count, nullopt if the reply cannot be read
        void tryImportFeedback(const Feedback& feedback, UserContext& context);

        boost::asio::io_context& _ioContext;
        boost::asio::io_context::strand _strand{ _ioContext };
        db::IDb& _db;
        core::http::IClient& _client;

        std::unordered_map<db::UserId, UserContext> _userContexts;

        // copies of the user contexts' state, for readers outside the strand
        mutable std::shared_mutex _statusMutex;
        std::unordered_map<db::UserId, SyncStatus> _statuses;
    };
} // namespace lms::feedback::listenBrainz
