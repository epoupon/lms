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

#include "ListenBrainzUtils.hpp"

#include <cassert>

#include <Wt/Json/Object.h>
#include <Wt/Json/Parser.h>

#include "database/ISession.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/User.hpp"

namespace lms::feedback::listenBrainz::utils
{
    std::string getListenBrainzToken(db::ISession& session, db::UserId userId)
    {
        std::string res;

        {
            auto transaction{ session.createReadTransaction() };

            if (const std::optional<db::User> user{ db::User::find(session, userId) })
                res = std::string{ user->getListenBrainzToken() };
        }

        return res;
    }

    std::optional<std::string> parseValidateToken(std::string_view msgBody)
    {
        try
        {
            Wt::Json::Object root;
            Wt::Json::parse(std::string{ msgBody }, root);

            if (!root.get("valid").orIfNull(false))
            {
                LOG(INFO, "Invalid listenbrainz user");
                return std::string{};
            }

            std::string listenBrainzUserName{ root.get("user_name").orIfNull("") };
            if (listenBrainzUserName.empty())
            {
                LOG(ERROR, "Cannot parse 'validate-token' result: no user name");
                return std::nullopt;
            }

            return listenBrainzUserName;
        }
        catch (const Wt::WException& e)
        {
            LOG(ERROR, "Cannot parse 'validate-token' result: " << std::string_view{ e.what() }.substr(0, 200));
            return std::nullopt;
        }
    }

    bool isStatusOk(std::string_view msgBody)
    {
        try
        {
            Wt::Json::Object root;
            Wt::Json::parse(std::string{ msgBody }, root);

            const std::string status{ root.get("status").orIfNull("") };
            return status == "ok";
        }
        catch (const Wt::WException&)
        {
            return false;
        }
    }

    int toLBScore(db::FeedbackValue value)
    {
        switch (value)
        {
        case db::FeedbackValue::Loved:
            return 1;
        case db::FeedbackValue::Hated:
            return -1;
        case db::FeedbackValue::None:
            break;
        }

        return 0;
    }

    std::optional<db::FeedbackValue> fromLBScore(int score)
    {
        switch (score)
        {
        case 1:
            return db::FeedbackValue::Loved;
        case -1:
            return db::FeedbackValue::Hated;
        case 0:
            return db::FeedbackValue::None;
        default:
            return std::nullopt;
        }
    }

    bool canBeFeedbacked(db::ISession& session, db::TrackId trackId)
    {
        auto transaction{ session.createReadTransaction() };

        const std::optional<db::Track> track{ db::Track::find(session, trackId) };
        if (!track)
            return false;

        if (!track->getRecordingMBID())
        {
            LOG(DEBUG, "Track cannot be fed back: no recording MBID");
            return false;
        }

        return true;
    }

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
        }

        return res;
    }
} // namespace lms::feedback::listenBrainz::utils
