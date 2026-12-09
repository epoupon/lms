/*
 * Copyright (C) 2023 Emeric Poupon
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

#include <boost/asio/io_context.hpp>
#include <memory>
#include <string>

#include "FeedbacksSynchronizer.hpp"
#include "IFeedbackBackend.hpp"

namespace lms::db
{
    class IDb;
}

namespace lms::feedback::listenBrainz
{
    class ListenBrainzBackend final : public IFeedbackBackend
    {
    public:
        ListenBrainzBackend(boost::asio::io_context& ioContext, db::IDb& db);
        ~ListenBrainzBackend() override;

    private:
        ListenBrainzBackend(const ListenBrainzBackend&) = delete;
        ListenBrainzBackend& operator=(const ListenBrainzBackend&) = delete;

        void onFeedbackChanged(db::ArtistFeedbackId id) override;
        void onFeedbackChanged(db::ReleaseFeedbackId id) override;
        void onFeedbackChanged(db::TrackFeedbackId id) override;
        bool canBeFeedbacked(db::ArtistId artistId) const override;
        bool canBeFeedbacked(db::ReleaseId releaseId) const override;
        bool canBeFeedbacked(db::TrackId trackId) const override;
        void requestImmediateImport(db::UserId userId) override;
        void requestImmediateExport(db::UserId userId) override;
        SyncStatus getSyncStatus(db::UserId userId) const override;

        boost::asio::io_context& _ioContext;
        db::IDb& _db;
        std::string _baseAPIUrl;
        std::unique_ptr<core::http::IClient> _client;
        FeedbacksSynchronizer _feedbacksSynchronizer;
    };
} // namespace lms::feedback::listenBrainz