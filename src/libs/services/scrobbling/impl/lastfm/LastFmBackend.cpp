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

#include "LastFmBackend.hpp"

#include <map>
#include <optional>

#include "core/IConfig.hpp"
#include "core/Service.hpp"
#include "core/http/IClient.hpp"
#include "database/IDb.hpp"
#include "database/ISession.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/User.hpp"

#include "LastFmUtils.hpp"

namespace lms::scrobbling::lastFm
{
    LastFmBackend::LastFmBackend(boost::asio::io_context& ioContext, db::IDb& db)
        : _db{ db }
        , _authBaseUrl{ core::Service<core::IConfig>::get()->getString("lastfm-auth-base-url", "https://www.last.fm") }
        , _client{ core::http::createClient(ioContext, core::Service<core::IConfig>::get()->getString("lastfm-api-base-url", "https://ws.audioscrobbler.com")) }
        , _synchronizer{ ioContext, db, *_client }
    {
        LMS_LOG_LASTFM(INFO, "Starting Last.fm backend");
    }

    LastFmBackend::~LastFmBackend()
    {
        LMS_LOG_LASTFM(INFO, "Stopped Last.fm backend");
    }

    void LastFmBackend::listenStarted(const Listen& listen)
    {
        _synchronizer.enqueListenNow(listen);
    }

    void LastFmBackend::listenFinished(const TimedListen& listen, std::optional<std::chrono::seconds> /*playedDuration*/)
    {
        _synchronizer.enqueListen(listen);
    }

    void LastFmBackend::addTimedListen(const TimedListen& timedListen)
    {
        _synchronizer.enqueListen(timedListen);
    }

    bool LastFmBackend::canBeScrobbled(db::TrackId trackId, std::optional<std::chrono::seconds> duration) const
    {
        db::ISession& session{ _db.getTLSSession() };
        auto transaction{ session.createReadTransaction() };

        const std::optional<db::Track> track{ db::Track::find(session, trackId) };
        if (!track)
            return false;

        if (!duration)
            return true;

        const bool res{ track->getDuration() >= std::chrono::seconds{ 30 } && (*duration >= std::chrono::minutes{ 4 } || *duration >= track->getDuration() / 2) };
        if (!res)
            LMS_LOG_LASTFM(DEBUG, "Track cannot be scrobbled: played duration too short (" << duration->count() << "s, total = " << std::chrono::duration_cast<std::chrono::seconds>(track->getDuration()).count() << "s)");

        return res;
    }

    void LastFmBackend::requestImmediateImport(db::UserId /*userId*/, const Wt::WDateTime& /*since*/)
    {
        // not implemented
    }

    void LastFmBackend::requestImmediateExport(db::UserId userId)
    {
        _synchronizer.requestImmediateExport(userId);
    }

    SyncStatus LastFmBackend::getSyncStatus(db::UserId userId) const
    {
        return _synchronizer.getSyncStatus(userId);
    }

    void LastFmBackend::initiateLastFmLink(db::UserId userId,
                                           std::string_view apiKey,
                                           std::string_view apiSecret,
                                           std::function<void(std::string_view authUrl)> onSuccess,
                                           std::function<void()> onFailure)
    {
        const std::string apiKeyStr{ apiKey };
        const std::string apiSecretStr{ apiSecret };

        const std::map<std::string, std::string> params{
            { "api_key", apiKeyStr },
            { "format", "json" },
            { "method", "auth.getToken" },
        };
        const std::string sig{ utils::computeApiSig(params, apiSecretStr) };

        core::http::ClientGETRequestParameters request;
        request.relativeUrl = "/2.0/?method=auth.getToken&api_key=" + apiKeyStr + "&api_sig=" + sig + "&format=json";
        request.onSuccessFunc = [this, userId, apiKeyStr, apiSecretStr, onSuccess = std::move(onSuccess), onFailure](const Wt::Http::Message& msg) {
            const std::string token{ utils::parseAuthToken(msg.body()) };
            if (token.empty())
            {
                LMS_LOG_LASTFM(WARNING, "auth.getToken: failed to parse token");
                onFailure();
                return;
            }

            {
                std::scoped_lock lock{ _pendingAuthsMutex };
                _pendingAuths[userId] = PendingAuth{ .apiKey = apiKeyStr, .apiSecret = apiSecretStr, .token = token };
            }

            const std::string authUrl{ _authBaseUrl + "/api/auth/?api_key=" + apiKeyStr + "&token=" + token };
            onSuccess(authUrl);
        };
        request.onFailureFunc = [onFailure = std::move(onFailure)](std::optional<int>) {
            LMS_LOG_LASTFM(WARNING, "auth.getToken: HTTP request failed");
            onFailure();
        };
        _client->sendGETRequest(std::move(request));
    }

    void LastFmBackend::continueLastFmLink(db::UserId userId,
                                           std::function<void()> onSuccess,
                                           std::function<void()> onFailure)
    {
        PendingAuth pending;
        {
            std::scoped_lock lock{ _pendingAuthsMutex };
            auto it{ _pendingAuths.find(userId) };
            if (it == _pendingAuths.end())
            {
                LMS_LOG_LASTFM(WARNING, "continueLastFmLink: no pending auth for user");
                onFailure();
                return;
            }
            pending = it->second;
        }

        const std::map<std::string, std::string> params{
            { "api_key", pending.apiKey },
            { "format", "json" },
            { "method", "auth.getSession" },
            { "token", pending.token },
        };
        const std::string sig{ utils::computeApiSig(params, pending.apiSecret) };

        core::http::ClientGETRequestParameters request;
        request.relativeUrl = "/2.0/?method=auth.getSession&api_key=" + pending.apiKey + "&token=" + pending.token + "&api_sig=" + sig + "&format=json";
        request.onSuccessFunc = [this, userId, pending, onSuccess = std::move(onSuccess), onFailure](const Wt::Http::Message& msg) {
            const std::string sessionKey{ utils::parseSessionKey(msg.body()) };
            if (sessionKey.empty())
            {
                LMS_LOG_LASTFM(WARNING, "auth.getSession: failed to parse session key");
                onFailure();
                return;
            }

            {
                db::ISession& session{ _db.getTLSSession() };
                auto transaction{ session.createWriteTransaction() };
                if (std::optional<db::User> user{ db::User::find(session, userId) })
                {
                    user->setLastFmApiKey(pending.apiKey);
                    user->setLastFmApiSecret(pending.apiSecret);
                    user->setLastFmSessionKey(sessionKey);
                    db::User::update(session, *user);
                }
            }

            {
                std::scoped_lock lock{ _pendingAuthsMutex };
                _pendingAuths.erase(userId);
            }

            LMS_LOG_LASTFM(INFO, "Last.fm account linked for user " << userId.toString());
            onSuccess();
        };
        request.onFailureFunc = [onFailure = std::move(onFailure)](std::optional<int>) {
            LMS_LOG_LASTFM(WARNING, "auth.getSession: HTTP request failed");
            onFailure();
        };

        _client->sendGETRequest(std::move(request));
    }
} // namespace lms::scrobbling::lastFm
