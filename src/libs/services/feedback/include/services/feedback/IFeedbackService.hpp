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

#include <memory>
#include <optional>

#include <Wt/WDateTime.h>
#include <boost/asio/io_context.hpp>

#include "database/objects/ArtistId.hpp"
#include "database/objects/ReleaseId.hpp"
#include "database/objects/TrackId.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/UserId.hpp"
#include "services/feedback/SyncStatus.hpp"

namespace lms::db
{
    class IDb;
}

namespace lms::feedback
{
    class IFeedbackService
    {
    public:
        virtual ~IFeedbackService() = default;

        virtual void setFeedback(db::UserId userId, db::ArtistId artistId, db::FeedbackValue value) = 0;
        virtual db::FeedbackValue getFeedback(db::UserId userId, db::ArtistId artistId) = 0;
        virtual Wt::WDateTime getFeedbackDateTime(db::UserId userId, db::ArtistId artistId) = 0;

        virtual void setRating(db::UserId userId, db::ArtistId artistId, std::optional<db::Rating> rating) = 0;
        virtual std::optional<db::Rating> getRating(db::UserId userId, db::ArtistId artistId) = 0;

        // Releases
        virtual void setFeedback(db::UserId userId, db::ReleaseId releaseId, db::FeedbackValue value) = 0;
        virtual db::FeedbackValue getFeedback(db::UserId userId, db::ReleaseId releaseId) = 0;
        virtual Wt::WDateTime getFeedbackDateTime(db::UserId userId, db::ReleaseId releaseId) = 0;

        virtual void setRating(db::UserId userId, db::ReleaseId releaseId, std::optional<db::Rating> rating) = 0;
        virtual std::optional<db::Rating> getRating(db::UserId userId, db::ReleaseId releaseId) = 0;

        // Tracks
        virtual void setFeedback(db::UserId userId, db::TrackId trackId, db::FeedbackValue value) = 0;
        virtual db::FeedbackValue getFeedback(db::UserId userId, db::TrackId trackId) = 0;
        virtual Wt::WDateTime getFeedbackDateTime(db::UserId userId, db::TrackId trackId) = 0;

        virtual void setRating(db::UserId userId, db::TrackId trackId, std::optional<db::Rating> rating) = 0;
        virtual std::optional<db::Rating> getRating(db::UserId userId, db::TrackId trackId) = 0;

        // Manually trigger an on-demand import of feedback (loved/hated tracks) from the given backend for this user (if supported)
        virtual void requestImmediateImport(db::UserId userId, db::FeedbackBackend backend) = 0;

        // Manually trigger an on-demand export of all existing local feedback (loved/hated tracks) to the given backend for this user (if supported)
        virtual void requestImmediateExport(db::UserId userId, db::FeedbackBackend backend) = 0;

        // Forget which of the user's feedbacks were sent or are waiting to be sent to the given backend
        virtual void resetExports(db::UserId userId, db::FeedbackBackend backend) = 0;

        // What the given backend is doing for this user
        virtual SyncStatus getSyncStatus(db::UserId userId, db::FeedbackBackend backend) const = 0;
    };

    std::unique_ptr<IFeedbackService> createFeedbackService(boost::asio::io_context& ioContext, db::IDb& db);

} // namespace lms::feedback
