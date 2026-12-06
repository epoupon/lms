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

#include "ListensSynchronizer.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <sstream>
#include <unordered_map>

#include <Wt/Json/Array.h>
#include <Wt/Json/Object.h>
#include <Wt/Json/Parser.h>
#include <Wt/Json/Serializer.h>
#include <Wt/Json/Value.h>
#include <boost/asio/bind_executor.hpp>
#include <boost/asio/post.hpp>

#include "core/http/IClient.hpp"
#include "database/IDb.hpp"
#include "database/ISession.hpp"
#include "database/objects/Artist.hpp"
#include "database/objects/Listen.hpp"
#include "database/objects/ListenBackendSync.hpp"
#include "database/objects/Release.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/TrackArtistLink.hpp"
#include "database/objects/User.hpp"

#include "ListensParser.hpp"
#include "Utils.hpp"

namespace lms::scrobbling::listenBrainz
{
    namespace
    {
        // 1, 2, 4 ... 64 minutes
        constexpr std::size_t maxExportRetryDoublings{ 6 };
        std::chrono::minutes getExportRetryDelay(std::size_t consecutiveFailures)
        {
            return std::chrono::minutes{ 1 << std::min(consecutiveFailures, maxExportRetryDoublings) };
        }

        // Sending this listen again cannot work: anything else is retried
        bool isListenRejected(std::optional<int> httpStatus)
        {
            if (!httpStatus)
                return false;

            switch (*httpStatus)
            {
            case 400: // invalid listen
            case 409: // Maloja: timestamp already used by another track
                return true;
            default:
                return false;
            }
        }

        struct Artist
        {
            std::string name;
            std::optional<core::UUID> mbid;
        };
        std::vector<Artist> getTrackArtists(db::ISession& session, db::TrackId trackId)
        {
            std::vector<Artist> artists;

            db::TrackArtistLink::find(session, db::TrackArtistLink::FindParameters{}.setTrack(trackId).setLinkType(db::TrackArtistLinkType::Artist), [&](const db::TrackArtistLink& trackArtistLink) {
                if (const std::optional<db::Artist> trackArtist{ db::Artist::find(session, trackArtistLink.getArtistId()) })
                    artists.emplace_back(Artist{ std::string{ trackArtistLink.getArtistName() }, trackArtist->getMBID() });
            });

            return artists;
        }

        std::optional<Wt::Json::Object> listenToJsonPayload(db::ISession& session, const scrobbling::Listen& listen, const Wt::WDateTime& timePoint)
        {
            auto transaction{ session.createReadTransaction() };

            const std::optional<db::Track> track{ db::Track::find(session, listen.trackId) };
            if (!track)
                return std::nullopt;

            const std::vector<Artist> artists{ getTrackArtists(session, track->getId()) };
            if (artists.empty())
            {
                LMS_LOG_LISTENBRAINZ(DEBUG, "Track cannot be scrobbled since it does not have any artist");
                return std::nullopt;
            }

            Wt::Json::Object additionalInfo;
            additionalInfo["listening_from"] = "LMS";
            additionalInfo["duration_ms"] = std::chrono::duration_cast<std::chrono::milliseconds>(track->getDuration()).count();
            const std::optional<db::Release> release{ db::Release::find(session, track->getReleaseId()) };
            if (release)
            {
                if (auto MBID{ release->getMBID() })
                    additionalInfo["release_mbid"] = Wt::Json::Value{ MBID->toString() };
                if (auto groupMBID{ release->getGroupMBID() })
                    additionalInfo["release_group_mbid"] = Wt::Json::Value{ groupMBID->toString() };
            }

            {
                Wt::Json::Array artistMBIDs;
                for (const Artist& artist : artists)
                {
                    if (artist.mbid)
                        artistMBIDs.push_back(Wt::Json::Value{ artist.mbid->toString() });
                }

                if (!artistMBIDs.empty())
                    additionalInfo["artist_mbids"] = std::move(artistMBIDs);
            }

            if (auto MBID{ track->getTrackMBID() })
                additionalInfo["track_mbid"] = Wt::Json::Value{ MBID->toString() };

            if (auto MBID{ track->getRecordingMBID() })
                additionalInfo["recording_mbid"] = Wt::Json::Value{ MBID->toString() };

            if (const std::optional<std::size_t> trackNumber{ track->getTrackNumber() })
                additionalInfo["tracknumber"] = Wt::Json::Value{ static_cast<long long int>(*trackNumber) };

            Wt::Json::Object trackMetadata;
            trackMetadata["additional_info"] = std::move(additionalInfo);
            trackMetadata["artist_name"] = Wt::Json::Value{ std::string{ track->getArtistDisplayName() } };
            trackMetadata["track_name"] = Wt::Json::Value{ std::string{ track->getName() } };
            if (release)
                trackMetadata["release_name"] = Wt::Json::Value{ std::string{ release->getName() } };

            Wt::Json::Object payload;
            payload["track_metadata"] = std::move(trackMetadata);
            if (timePoint.isValid())
                payload["listened_at"] = Wt::Json::Value{ static_cast<long long int>(timePoint.toTime_t()) };

            return payload;
        }

        std::string listenToJsonString(db::ISession& session, const scrobbling::Listen& listen, const Wt::WDateTime& timePoint, std::string_view listenType)
        {
            std::string res;

            std::optional<Wt::Json::Object> payload{ listenToJsonPayload(session, listen, timePoint) };
            if (!payload)
                return res;

            Wt::Json::Object root;
            root["listen_type"] = Wt::Json::Value{ std::string{ listenType } };
            root["payload"] = Wt::Json::Array{ std::move(*payload) };

            res = Wt::Json::serialize(root);
            return res;
        }

        std::optional<std::size_t> parseListenCount(std::string_view msgBody)
        {
            try
            {
                Wt::Json::Object root;
                Wt::Json::parse(std::string{ msgBody }, root);

                const Wt::Json::Object& payload{ static_cast<const Wt::Json::Object&>(root.get("payload")) };
                return static_cast<int>(payload.get("count"));
            }
            catch (const Wt::WException& e)
            {
                LMS_LOG_LISTENBRAINZ(ERROR, "Cannot parse listen count response: " << e.what());
                return std::nullopt;
            }
        }

        std::string toLogString(const SyncStatus::Failure& failure)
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
                res = "server error";
                break;
            case SyncStatus::Failure::Reason::UnexpectedReply:
                res = "unexpected reply";
                break;
            case SyncStatus::Failure::Reason::DailyLimitReached:
                res = "daily limit reached";
                break;
            }

            if (failure.httpStatus)
                res += ", HTTP status " + std::to_string(*failure.httpStatus);

            return res;
        }

        db::TrackId tryGetMatchingTrack(db::ISession& session, const Listen& listen)
        {
            using namespace db;

            auto transaction{ session.createReadTransaction() };

            // first try to match using track MBID, and then fallback on possibly ambiguous info
            if (listen.trackMBID)
            {
                const auto tracks{ Track::findByMBID(session, *listen.trackMBID) };
                // if duplicated files, do not record it (let the user correct its database)
                if (tracks.size() == 1)
                {
                    LMS_LOG_LISTENBRAINZ(DEBUG, "Matched listen '" << listen << "' using track MBID");
                    return tracks.front().getId();
                }
                else if (tracks.size() > 1)
                {
                    LMS_LOG_LISTENBRAINZ(DEBUG, "Too many matches for listen '" << listen << "' using track MBID!");
                    return {};
                }
            }

            if (listen.recordingMBID)
            {
                const auto tracks{ Track::findByRecordingMBID(session, *listen.recordingMBID) };
                // if duplicated files, do not record it (let the user correct its database)
                if (tracks.size() == 1)
                {
                    LMS_LOG_LISTENBRAINZ(DEBUG, "Matched listen '" << listen << "' using recording MBID");
                    return tracks.front().getId();
                }
                else if (tracks.size() > 1)
                {
                    LMS_LOG_LISTENBRAINZ(DEBUG, "Too many matches for listen '" << listen << "' using recording MBID!");
                    return {};
                }
            }

            assert(!listen.trackName.empty() && !listen.artistName.empty());

            // TODO check release MBID?
            Track::FindParameters params;
            params.setName(listen.trackName);
            params.setReleaseName(listen.releaseName);
            params.setArtistName(listen.artistName);
            if (listen.trackNumber)
                params.setTrackNumber(*listen.trackNumber);

            const auto tracks{ Track::findIds(session, params) };
            // conservative behavior: in case of multiple matches: reject
            if (tracks.size() == 1)
            {
                LMS_LOG_LISTENBRAINZ(DEBUG, "Matched listen '" << listen << "' using metadata");
                return tracks.front();
            }
            else if (tracks.size() > 1)
            {
                LMS_LOG_LISTENBRAINZ(DEBUG, "Too many matches for listen '" << listen << "' using metadata");
                return {};
            }

            LMS_LOG_LISTENBRAINZ(DEBUG, "No match for listen '" << listen << "'");
            return {};
        }
    } // namespace

    ListensSynchronizer::ListensSynchronizer(boost::asio::io_context& ioContext, db::IDb& db, core::http::IClient& client)
        : _ioContext{ ioContext }
        , _db{ db }
        , _client{ client }
    {
        // resume the exports interrupted by the last shutdown
        boost::asio::post(_ioContext, [this] { requestExportForEnabledUsers(); });
    }

    ListensSynchronizer::~ListensSynchronizer() = default;

    void ListensSynchronizer::enqueListen(const TimedListen& listen)
    {
        assert(listen.listenedAt.isValid());

        saveListen(listen, db::SyncState::PendingAdd);
        boost::asio::post(boost::asio::bind_executor(_strand, [this, userId = listen.userId] {
            startExport(getUserContext(userId));
        }));
    }

    void ListensSynchronizer::enqueListenNow(const scrobbling::Listen& listen)
    {
        const std::string bodyText{ listenToJsonString(_db.getTLSSession(), listen, {}, "playing_now") };
        if (bodyText.empty())
            return;

        const std::string listenBrainzToken{ utils::getListenBrainzToken(_db.getTLSSession(), listen.userId) };
        if (listenBrainzToken.empty())
            return;

        // sent now or not at all: a late "playing now" would show a track that may no longer play
        core::http::ClientPOSTRequestParameters request;
        request.relativeUrl = "/1/submit-listens";
        request.priority = core::http::ClientRequestParameters::Priority::High;
        request.dropIfRateLimited = true;
        request.message.addBodyText(bodyText);
        request.message.addHeader("Authorization", "Token " + listenBrainzToken);
        request.message.addHeader("Content-Type", "application/json");
        _client.sendPOSTRequest(std::move(request));
    }

    void ListensSynchronizer::requestImmediateImport(db::UserId userId, const Wt::WDateTime& since)
    {
        boost::asio::post(boost::asio::bind_executor(_strand, [this, userId, since] {
            UserContext& context{ getUserContext(userId) };
            if (context.import.state == SyncStatus::Import::State::Running)
            {
                LMS_LOG_LISTENBRAINZ(DEBUG, "Import already in progress for this user, ignoring manual trigger");
                return;
            }

            startImport(context, since);
        }));
    }

    void ListensSynchronizer::requestImmediateExport(db::UserId userId)
    {
        boost::asio::post(boost::asio::bind_executor(_strand, [this, userId] {
            UserContext& context{ getUserContext(userId) };
            // asked for by the user (backend turned on, token changed): no reason to wait for the end of a retry delay
            if (context.exportState.retryTimer.cancel() > 0)
            {
                context.exportState.retry.reset();
                publishStatus(context);
                sendNextListen(context);
                return;
            }

            startExport(context);
        }));
    }

    SyncStatus ListensSynchronizer::getSyncStatus(db::UserId userId) const
    {
        std::shared_lock lock{ _statusMutex };

        const auto it{ _statuses.find(userId) };
        return it != std::cend(_statuses) ? it->second : SyncStatus{};
    }

    void ListensSynchronizer::publishStatus(const UserContext& context)
    {
        assert(_strand.running_in_this_thread());

        SyncStatus status;
        status.retry = context.exportState.retry;
        if (context.import.state)
        {
            const bool running{ *context.import.state == SyncStatus::Import::State::Running };
            status.lastImport = SyncStatus::Import{
                .state = *context.import.state,
                .reachedDateTime = (running && context.import.fetchedListenCount > 0) ? context.import.maxDateTime : Wt::WDateTime{},
                .importedCount = context.import.importedListenCount,
                .failure = context.import.failure,
            };
        }

        std::unique_lock lock{ _statusMutex };
        _statuses.insert_or_assign(context.userId, status);
    }

    void ListensSynchronizer::startExport(UserContext& context)
    {
        assert(_strand.running_in_this_thread());

        // the running export picks up what was queued meanwhile, and a pending retry keeps its delay
        if (context.exportState.exporting)
            return;

        context.exportState.exporting = true;
        sendNextListen(context);
    }

    void ListensSynchronizer::requestExportForEnabledUsers()
    {
        std::vector<db::UserId> userIds;
        {
            db::ISession& session{ _db.getTLSSession() };
            auto transaction{ session.createReadTransaction() };

            db::User::find(session, db::User::FindParameters{}, [&](const db::User& user) {
                if (user.getScrobblingBackends().contains(db::ScrobblingBackend::ListenBrainz))
                    userIds.push_back(user.getId());
            });
        }

        for (const db::UserId userId : userIds)
            requestImmediateExport(userId);
    }

    bool ListensSynchronizer::saveListen(const TimedListen& listen, db::SyncState scrobblingState)
    {
        db::ISession& session{ _db.getTLSSession() };
        auto transaction{ session.createWriteTransaction() }; // TODO: unique only if needed

        bool listenCreated{};
        std::optional<db::Listen> dbListen{ db::Listen::find(session, listen.userId, listen.trackId, listen.listenedAt) };
        if (!dbListen)
        {
            const std::optional<db::User> user{ db::User::find(session, listen.userId) };
            if (!user)
                return false;

            const std::optional<db::Track> track{ db::Track::find(session, listen.trackId) };
            if (!track)
                return false;

            dbListen = db::Listen::create(session, user->getId(), track->getId(), listen.listenedAt);
            listenCreated = true;
            LMS_LOG_LISTENBRAINZ(DEBUG, "Listen created for user " << user->getLoginName() << ", track '" << track->getName() << "' at " << listen.listenedAt.toString());
        }

        std::optional<db::ListenBackendSync> sync{ db::ListenBackendSync::find(session, dbListen->getId(), db::ScrobblingBackend::ListenBrainz) };
        if (!sync)
            sync = db::ListenBackendSync::create(session, dbListen->getId(), db::ScrobblingBackend::ListenBrainz);
        else if (sync->getSyncState() == scrobblingState)
            return listenCreated;

        sync->setSyncState(scrobblingState);
        db::ListenBackendSync::update(session, *sync);
        return listenCreated;
    }

    void ListensSynchronizer::dropSync(db::ListenBackendSyncId syncId)
    {
        db::ISession& session{ _db.getTLSSession() };
        auto transaction{ session.createWriteTransaction() };

        db::ListenBackendSync::destroy(session, std::array{ syncId });
    }

    bool ListensSynchronizer::markListenSynchronized(db::ListenBackendSyncId syncId)
    {
        db::ISession& session{ _db.getTLSSession() };
        auto transaction{ session.createWriteTransaction() };

        // gone if the backend was turned off while the listen was being sent
        std::optional<db::ListenBackendSync> sync{ db::ListenBackendSync::find(session, syncId) };
        if (!sync || sync->getSyncState() == db::SyncState::Synchronized)
            return false;

        sync->setSyncState(db::SyncState::Synchronized);
        db::ListenBackendSync::update(session, *sync);
        return true;
    }

    void ListensSynchronizer::sendNextListen(UserContext& context)
    {
        assert(_strand.running_in_this_thread());

        const std::string listenBrainzToken{ utils::getListenBrainzToken(_db.getTLSSession(), context.userId) };
        if (listenBrainzToken.empty())
        {
            context.exportState.exporting = false;
            return;
        }

        db::ListenBackendSyncId syncId;
        std::string bodyText;
        while (bodyText.empty())
        {
            std::optional<TimedListen> listen;
            {
                db::ISession& session{ _db.getTLSSession() };
                auto transaction{ session.createReadTransaction() };

                db::ListenBackendSync::FindParameters params;
                params.setUser(context.userId)
                    .setBackend(db::ScrobblingBackend::ListenBrainz)
                    .setSyncState(db::SyncState::PendingAdd)
                    .setRange(db::Range{ 0, 1 });

                db::ListenBackendSync::find(session, params, [&](const db::ListenBackendSync& sync) {
                    const std::optional<db::Listen> dbListen{ db::Listen::find(session, sync.getListenId()) };
                    syncId = sync.getId();
                    listen = TimedListen{ { dbListen->getUserId(), dbListen->getTrackId() }, dbListen->getDateTime() };
                });
            }

            if (!listen)
            {
                context.exportState.exporting = false;
                return;
            }

            bodyText = listenToJsonString(_db.getTLSSession(), *listen, listen->listenedAt, "single");
            if (bodyText.empty())
            {
                LMS_LOG_LISTENBRAINZ(DEBUG, "Listen cannot be scrobbled (no artist tag): dropping it");
                dropSync(syncId);
            }
        }

        core::http::ClientPOSTRequestParameters request;
        request.relativeUrl = "/1/submit-listens";
        request.priority = core::http::ClientRequestParameters::Priority::Normal;
        request.message.addBodyText(bodyText);
        request.message.addHeader("Authorization", "Token " + listenBrainzToken);
        request.message.addHeader("Content-Type", "application/json");
        request.onSuccessFunc = [this, syncId, &context](const Wt::Http::Message& msg) {
            // likely not from ListenBrainz (proxy, captive portal...): the listen may not have been received
            const bool accepted{ utils::isStatusOk(msg.body()) };
            if (!accepted)
                LMS_LOG_LISTENBRAINZ(WARNING, "Cannot understand the reply to a sent listen, will send it again: '" << std::string_view{ msg.body() }.substr(0, 200) << "'");

            boost::asio::post(boost::asio::bind_executor(_strand, [this, syncId, accepted, &context] {
                if (!accepted)
                {
                    scheduleExportRetry(context, SyncStatus::Failure{ .reason = SyncStatus::Failure::Reason::UnexpectedReply, .httpStatus = 200 });
                    return;
                }

                if (markListenSynchronized(syncId) && context.listenCount)
                    (*context.listenCount)++;

                context.exportState.consecutiveFailures = 0;
                sendNextListen(context);
            }));
        };
        request.onFailureFunc = [this, syncId, &context](std::optional<int> httpStatus) {
            boost::asio::post(boost::asio::bind_executor(_strand, [this, syncId, httpStatus, &context] {
                if (!isListenRejected(httpStatus))
                {
                    scheduleExportRetry(context, SyncStatus::Failure::fromHttpStatus(httpStatus));
                    return;
                }

                LMS_LOG_LISTENBRAINZ(ERROR, "Server rejected a listen (HTTP status " << *httpStatus << "): dropping it");
                dropSync(syncId);
                sendNextListen(context);
            }));
        };

        _client.sendPOSTRequest(std::move(request));
    }

    void ListensSynchronizer::scheduleExportRetry(UserContext& context, const SyncStatus::Failure& failure)
    {
        assert(_strand.running_in_this_thread());

        const std::size_t failureCount{ context.exportState.consecutiveFailures++ };
        const std::chrono::minutes retryDelay{ getExportRetryDelay(failureCount) };
        if (failureCount == maxExportRetryDoublings)
            LMS_LOG_LISTENBRAINZ(WARNING, "Still cannot send listens for user " << context.userId.toString() << ", now retrying every " << retryDelay.count() << " minutes: is the server down or misconfigured?");
        else
            LMS_LOG_LISTENBRAINZ(INFO, "Cannot send listens, retrying in " << retryDelay.count() << " minutes");

        context.exportState.retry = SyncStatus::Retry{ .failure = failure, .dateTime = Wt::WDateTime{ std::chrono::system_clock::now() + retryDelay } };
        publishStatus(context);
        context.exportState.retryTimer.expires_after(retryDelay);
        context.exportState.retryTimer.async_wait(boost::asio::bind_executor(_strand, [this, &context](const boost::system::error_code& ec) {
            if (ec)
                return; // cancelled on shutdown or by requestImmediateExport

            context.exportState.retry.reset();
            publishStatus(context);
            sendNextListen(context);
        }));
    }

    ListensSynchronizer::UserContext& ListensSynchronizer::getUserContext(db::UserId userId)
    {
        assert(_strand.running_in_this_thread());

        auto itContext{ _userContexts.find(userId) };
        if (itContext == std::cend(_userContexts))
        {
            std::tie(itContext, std::ignore) = _userContexts.try_emplace(userId, userId, _ioContext);
        }

        return itContext->second;
    }

    void ListensSynchronizer::startImport(UserContext& context, const Wt::WDateTime& since)
    {
        context.import.state = SyncStatus::Import::State::Running;
        context.import.listenBrainzUserName = "";
        context.import.minDateTime = since;
        context.import.maxDateTime = {};
        context.import.fetchedListenCount = 0;
        context.import.matchedListenCount = 0;
        context.import.importedListenCount = 0;
        context.import.pendingListenCount = std::nullopt;
        context.import.failure = std::nullopt;
        publishStatus(context);

        enqueValidateToken(context);
    }

    void ListensSynchronizer::onImportEnded(UserContext& context)
    {
        boost::asio::post(boost::asio::bind_executor(_strand, [this, &context] {
            LMS_LOG_LISTENBRAINZ(INFO, "Import done for listenbrainz user '" << context.import.listenBrainzUserName << "', fetched: " << context.import.fetchedListenCount << ", matched: " << context.import.matchedListenCount << ", imported: " << context.import.importedListenCount);
            context.import.state = SyncStatus::Import::State::Done;
            publishStatus(context);
        }));
    }

    void ListensSynchronizer::onImportFailed(UserContext& context, core::LiteralString failedRequest, const SyncStatus::Failure& failure)
    {
        boost::asio::post(boost::asio::bind_executor(_strand, [this, &context, failedRequest, failure] {
            std::ostringstream fetched;
            fetched << context.import.fetchedListenCount;
            if (context.import.pendingListenCount)
                fetched << " of " << *context.import.pendingListenCount;

            LMS_LOG_LISTENBRAINZ(WARNING, "Import stopped early for listenbrainz user '" << context.import.listenBrainzUserName << "': cannot get " << failedRequest << " (" << toLogString(failure) << "), fetched: " << fetched.str() << ", matched: " << context.import.matchedListenCount << ", imported: " << context.import.importedListenCount);
            context.import.state = SyncStatus::Import::State::Failed;
            context.import.failure = failure;
            publishStatus(context);
        }));
    }

    void ListensSynchronizer::enqueValidateToken(UserContext& context)
    {
        assert(context.import.listenBrainzUserName.empty());

        const std::string listenBrainzToken{ utils::getListenBrainzToken(_db.getTLSSession(), context.userId) };
        if (listenBrainzToken.empty())
        {
            onImportEnded(context);
            return;
        }

        core::http::ClientGETRequestParameters request;
        request.priority = core::http::ClientRequestParameters::Priority::Low;
        request.relativeUrl = "/1/validate-token";
        request.headers = { { "Authorization", "Token " + listenBrainzToken } };
        request.onSuccessFunc = [this, &context](const Wt::Http::Message& msg) {
            std::optional<std::string> listenBrainzUserName{ utils::parseValidateToken(msg.body()) };
            boost::asio::post(boost::asio::bind_executor(_strand, [this, listenBrainzUserName = std::move(listenBrainzUserName), &context]() mutable {
                if (!listenBrainzUserName)
                {
                    onImportFailed(context, "token validation", SyncStatus::Failure{ .reason = SyncStatus::Failure::Reason::UnexpectedReply, .httpStatus = 200 });
                    return;
                }
                if (listenBrainzUserName->empty())
                {
                    onImportFailed(context, "token validation", SyncStatus::Failure{ .reason = SyncStatus::Failure::Reason::AccessRefused, .httpStatus = 200 });
                    return;
                }

                context.import.listenBrainzUserName = std::move(*listenBrainzUserName);
                enqueGetListenCount(context);
            }));
        };
        request.onFailureFunc = [this, &context](std::optional<int> httpStatus) {
            onImportFailed(context, "token validation", SyncStatus::Failure::fromHttpStatus(httpStatus));
        };
        request.onAbortFunc = [this, &context] {
            onImportEnded(context);
        };

        _client.sendGETRequest(std::move(request));
    }

    void ListensSynchronizer::enqueGetListenCount(UserContext& context)
    {
        assert(!context.import.listenBrainzUserName.empty());

        core::http::ClientGETRequestParameters request;
        request.relativeUrl = "/1/user/" + std::string{ context.import.listenBrainzUserName } + "/listen-count";
        request.priority = core::http::ClientRequestParameters::Priority::Low;
        request.onSuccessFunc = [this, &context](const Wt::Http::Message& msg) {
            const auto listenCount{ parseListenCount(msg.body()) };
            boost::asio::post(boost::asio::bind_executor(_strand, [this, listenCount, &context] {
                if (!listenCount)
                {
                    onImportFailed(context, "listen count", SyncStatus::Failure{ .reason = SyncStatus::Failure::Reason::UnexpectedReply, .httpStatus = 200 });
                    return;
                }

                LMS_LOG_LISTENBRAINZ(DEBUG, "Listen count for listenbrainz user '" << context.import.listenBrainzUserName << "' = " << *listenCount);

                if (context.listenCount && *context.listenCount == *listenCount)
                {
                    onImportEnded(context);
                    return;
                }

                context.import.pendingListenCount = listenCount;
                context.import.maxDateTime = Wt::WDateTime::currentDateTime();
                enqueGetListens(context);
            }));
        };
        request.onFailureFunc = [this, &context](std::optional<int> httpStatus) {
            onImportFailed(context, "listen count", SyncStatus::Failure::fromHttpStatus(httpStatus));
        };
        request.onAbortFunc = [this, &context] {
            onImportEnded(context);
        };

        _client.sendGETRequest(std::move(request));
    }

    void ListensSynchronizer::enqueGetListens(UserContext& context)
    {
        assert(!context.import.listenBrainzUserName.empty());

        core::http::ClientGETRequestParameters request;
        request.relativeUrl = "/1/user/" + context.import.listenBrainzUserName + "/listens?max_ts=" + std::to_string(context.import.maxDateTime.toTime_t());
        request.priority = core::http::ClientRequestParameters::Priority::Low;
        request.onSuccessFunc = [this, &context](const Wt::Http::Message& msg) {
            std::string body{ msg.body() };
            boost::asio::post(boost::asio::bind_executor(_strand, [this, body = std::move(body), &context] {
                if (!processGetListensResponse(body, context))
                {
                    onImportFailed(context, "listens", SyncStatus::Failure{ .reason = SyncStatus::Failure::Reason::UnexpectedReply, .httpStatus = 200 });
                    return;
                }

                publishStatus(context);
                const bool historyEnded{ !context.import.maxDateTime.isValid() };
                // only a fetch of the whole history tells whether every listen is already here
                if (historyEnded)
                    context.listenCount = context.import.pendingListenCount;

                if (historyEnded || (context.import.minDateTime.isValid() && context.import.maxDateTime <= context.import.minDateTime))
                {
                    onImportEnded(context);
                    return;
                }

                enqueGetListens(context);
            }));
        };
        request.onFailureFunc = [this, &context](std::optional<int> httpStatus) {
            onImportFailed(context, "listens", SyncStatus::Failure::fromHttpStatus(httpStatus));
        };
        request.onAbortFunc = [this, &context] {
            onImportEnded(context);
        };

        _client.sendGETRequest(std::move(request));
    }

    bool ListensSynchronizer::processGetListensResponse(std::string_view msgBody, UserContext& context)
    {
        const std::optional<ListensParser::Result> result{ ListensParser::parse(msgBody) };
        if (!result)
            return false;

        db::ISession& session{ _db.getTLSSession() };

        context.import.maxDateTime = {}; // invalidate to break in case no more listens are fetched
        context.import.fetchedListenCount += result->listenCount;

        for (const Listen& parsedListen : result->listens)
        {
            // update oldest listen for the next query
            if (!parsedListen.listenedAt.isValid())
            {
                LMS_LOG_LISTENBRAINZ(DEBUG, "Skipping entry due to invalid listenedAt");
                continue;
            }

            if (!context.import.maxDateTime.isValid() || context.import.maxDateTime > parsedListen.listenedAt)
                context.import.maxDateTime = parsedListen.listenedAt;

            if (context.import.minDateTime.isValid() && parsedListen.listenedAt < context.import.minDateTime)
                continue;

            if (const db::TrackId trackId{ tryGetMatchingTrack(session, parsedListen) }; trackId.isValid())
            {
                context.import.matchedListenCount++;

                const scrobbling::TimedListen listen{ { context.userId, trackId }, parsedListen.listenedAt };
                if (saveListen(listen, db::SyncState::Synchronized))
                    context.import.importedListenCount++;
            }
        }

        return true;
    }
} // namespace lms::scrobbling::listenBrainz
