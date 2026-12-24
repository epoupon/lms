/*
 * Copyright (C) 2018 Emeric Poupon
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

#include "MediaPlayer.hpp"

#include <algorithm>

#include <Wt/Json/Object.h>
#include <Wt/Json/Parser.h>
#include <Wt/Json/Serializer.h>
#include <Wt/Json/Value.h>
#include <Wt/WPushButton.h>

#include "core/ILogger.hpp"
#include "core/String.hpp"
#include "core/media/Codec.hpp"

#include "database/ISession.hpp"
#include "database/Types.hpp"
#include "database/objects/Artist.hpp"
#include "database/objects/Release.hpp"
#include "database/objects/Track.hpp"
#include "database/objects/TrackList.hpp"
#include "database/objects/Types.hpp"
#include "database/objects/User.hpp"

#include "LmsApplication.hpp"
#include "Utils.hpp"
#include "WebStorage.hpp"
#include "resource/ArtworkResource.hpp"
#include "resource/AudioFileResource.hpp"
#include "resource/AudioTranscodingResource.hpp"

namespace lms::ui
{
    namespace
    {
        constexpr std::string_view settingsStorageKey{ "mediaplayer.settings" };

        Wt::WString transcodingOutputFormatToLabel(MediaPlayer::Format format)
        {
            const std::optional<audio::TranscodeOutputFormat> outputFormat{ utils::toSupportedTranscodeOutputFormat(format) };
            if (!outputFormat)
                return Wt::WString::fromUTF8("?");

            return Wt::WString::fromUTF8(core::media::getCodecDesc(outputFormat->codec).longName.c_str());
        }

        Wt::WString transcodingActiveLabel(const MediaPlayer::Settings::Transcoding& transcoding)
        {
            if (transcoding.mode == MediaPlayer::Settings::Transcoding::Mode::Never)
                return {};

            return Wt::WString::tr("Lms.Player.transcoding-active")
                .arg(transcodingOutputFormatToLabel(transcoding.format))
                .arg(static_cast<unsigned>(transcoding.bitrate) / 1000);
        }

        Wt::Json::Object transcodingSettingsToJSObject(const MediaPlayer::Settings::Transcoding& transcoding)
        {
            Wt::Json::Object res;
            res["mode"] = static_cast<int>(transcoding.mode);
            res["format"] = static_cast<int>(transcoding.format);
            res["bitrate"] = static_cast<int>(transcoding.bitrate);

            return res;
        }

        std::string transcodingSettingsToJSString(const MediaPlayer::Settings::Transcoding& transcoding)
        {
            return Wt::Json::serialize(transcodingSettingsToJSObject(transcoding));
        }

        // Persisted to the browser's local storage, so keep it free of derived/localized fields that would go stale there
        Wt::Json::Object settingsToJSObject(const MediaPlayer::Settings& settings)
        {
            namespace Json = Wt::Json;

            Json::Object res;

            res["transcoding"] = transcodingSettingsToJSObject(settings.transcoding);

            {
                Json::Object replayGain;
                replayGain["mode"] = static_cast<int>(settings.replayGain.mode);
                replayGain["preAmpGain"] = settings.replayGain.preAmpGain;
                replayGain["preAmpGainIfNoInfo"] = settings.replayGain.preAmpGainIfNoInfo;
                res["replayGain"] = std::move(replayGain);
            }

            return res;
        }

        std::string settingsToJSString(const MediaPlayer::Settings& settings)
        {
            return Wt::Json::serialize(settingsToJSObject(settings));
        }

        std::optional<MediaPlayer::Settings::Transcoding::Mode> transcodingModeFromString(const std::string& str)
        {
            const auto value{ core::stringUtils::readAs<int>(str) };
            if (!value)
                return std::nullopt;

            MediaPlayer::Settings::Transcoding::Mode mode{ static_cast<MediaPlayer::Settings::Transcoding::Mode>(*value) };
            switch (mode)
            {
            case MediaPlayer::Settings::Transcoding::Mode::Never:
            case MediaPlayer::Settings::Transcoding::Mode::Always:
            case MediaPlayer::Settings::Transcoding::Mode::IfFormatNotSupported:
                return mode;
            }

            return std::nullopt;
        }

        std::optional<MediaPlayer::Format> formatFromString(const std::string& str)
        {
            const auto value{ core::stringUtils::readAs<int>(str) };
            if (!value)
                return std::nullopt;

            MediaPlayer::Format format{ static_cast<MediaPlayer::Format>(*value) };
            switch (format)
            {
            case MediaPlayer::Format::MP3:
            case MediaPlayer::Format::OGG_OPUS:
            case MediaPlayer::Format::OGG_VORBIS:
                return format;
            }

            return std::nullopt;
        }

        std::optional<MediaPlayer::Bitrate> bitrateFromInt(int bitRate)
        {
            if (!db::isAudioBitrateAllowed(bitRate))
                return std::nullopt;

            return bitRate;
        }

        std::optional<MediaPlayer::Settings::ReplayGain::Mode> replayGainModeFromString(const std::string& str)
        {
            const auto value{ core::stringUtils::readAs<int>(str) };
            if (!value)
                return std::nullopt;

            MediaPlayer::Settings::ReplayGain::Mode mode{ static_cast<MediaPlayer::Settings::ReplayGain::Mode>(*value) };
            switch (mode)
            {
            case MediaPlayer::Settings::ReplayGain::Mode::None:
            case MediaPlayer::Settings::ReplayGain::Mode::Auto:
            case MediaPlayer::Settings::ReplayGain::Mode::Track:
            case MediaPlayer::Settings::ReplayGain::Mode::Release:
                return mode;
            }

            return std::nullopt;
        }

        std::optional<float> replayGainPreAmpGainFromString(const std::string& str)
        {
            const auto value{ core::stringUtils::readAs<double>(str) };
            if (!value)
                return std::nullopt;

            return std::clamp(*value, (double)MediaPlayer::Settings::ReplayGain::minPreAmpGain, (double)MediaPlayer::Settings::ReplayGain::maxPreAmpGain);
        }

        MediaPlayer::Settings settingsfromJSString(const std::string& strSettings)
        {
            using Settings = MediaPlayer::Settings;
            namespace Json = Wt::Json;
            Json::Object parsedSettings;

            Json::parse(strSettings, parsedSettings);

            MediaPlayer::Settings settings;

            {
                const Json::Value transcodingValue{ parsedSettings.get("transcoding") };
                if (transcodingValue.type() == Json::Type::Object)
                {
                    const Json::Object transcoding{ transcodingValue };
                    settings.transcoding.mode = transcodingModeFromString(transcoding.get("mode").toString().orIfNull("")).value_or(Settings::Transcoding::defaultMode);
                    settings.transcoding.format = formatFromString(transcoding.get("format").toString().orIfNull("")).value_or(Settings::Transcoding::defaultFormat);
                    settings.transcoding.bitrate = bitrateFromInt(transcoding.get("bitrate").toNumber().orIfNull(0)).value_or(Settings::Transcoding::defaultBitrate);
                }
            }
            {
                const Json::Value replayGainValue{ parsedSettings.get("replayGain") };
                if (replayGainValue.type() == Json::Type::Object)
                {
                    const Json::Object replayGain{ replayGainValue };
                    settings.replayGain.mode = replayGainModeFromString(replayGain.get("mode").toString().orIfNull("")).value_or(Settings::ReplayGain::defaultMode);
                    settings.replayGain.preAmpGain = replayGainPreAmpGainFromString(replayGain.get("preAmpGain").toString().orIfNull("")).value_or(Settings::ReplayGain::defaultPreAmpGain);
                    settings.replayGain.preAmpGainIfNoInfo = replayGainPreAmpGainFromString(replayGain.get("preAmpGainIfNoInfo").toString().orIfNull("")).value_or(Settings::ReplayGain::defaultPreAmpGain);
                }
            }

            return settings;
        }
    } // namespace

    MediaPlayer::MediaPlayer()
        : Wt::WTemplate{ Wt::WString::tr("Lms.MediaPlayer.template") }
        , playPrevious{ this, "playPrevious" }
        , playNext{ this, "playNext" }
        , scrobbleListenNow{ this, "scrobbleListenNow" }
        , scrobbleListenFinished{ this, "scrobbleListenFinished" }
        , playbackEnded{ this, "playbackEnded" }
    {
        addFunction("tr", &Wt::WTemplate::Functions::tr);

        _audioTranscodingResource = std::make_unique<AudioTranscodingResource>();
        _audioFileResource = std::make_unique<AudioFileResource>();

        _title = bindNew<Wt::WText>("title");
        _artists = bindNew<Wt::WContainerWidget>("artist");
        _release = bindNew<Wt::WAnchor>("release");
        _separator = bindNew<Wt::WText>("separator");
        _playQueue = bindNew<Wt::WPushButton>("playqueue-btn", Wt::WString::tr("Lms.MediaPlayer.template.playqueue-btn").arg(0), Wt::TextFormat::XHTML);
        _playQueue->setLink(Wt::WLink{ Wt::LinkType::InternalPath, "/playqueue" });
        _playQueue->setToolTip(tr("Lms.PlayQueue.playqueue"));

        {
            Settings defaultSettings;

            std::ostringstream oss;
            oss << jsRef() + ".mediaplayer = new LMS.MediaPlayer("
                << jsRef()
                << ", " << transcodingSettingsToJSString(defaultSettings.transcoding)
                << ")";

            LMS_LOG(UI, DEBUG, "Running js = '" << oss.str() << "'");
            doJavaScript(oss.str());
        }

        LmsApp->getWebStorage().getItem(*this, settingsStorageKey, [this](std::optional<std::string> value) {
            const Settings settings{ value ? settingsfromJSString(*value) : Settings{} };

            _settings = settings;
            pushTranscodingSettingsToJs(settings.transcoding);

            settingsLoaded.emit();
        });
    }

    MediaPlayer::~MediaPlayer() = default;

    void MediaPlayer::loadTrack(db::TrackId trackId, bool play, float replayGain)
    {
        LMS_LOG(UI, DEBUG, "Playing track ID = " << trackId.toString());

        std::ostringstream oss;
        {
            auto transaction{ LmsApp->getDbSession().createReadTransaction() };

            const auto track{ db::Track::find(LmsApp->getDbSession(), trackId) };
            if (!track)
                return;

            const std::optional<db::Release> release{ db::Release::find(LmsApp->getDbSession(), track->getReleaseId()) };

            const std::string transcodingResource{ _audioTranscodingResource->getUrl(trackId) };
            const std::string nativeResource{ _audioFileResource->getUrl(trackId) };

            const auto artistDisplayInfo{ utils::computeArtistDisplayInfo(*track, db::TrackArtistLinkType::Artist) };
            const std::string displayTitle{ utils::computeTrackDisplayInfo(*track).title };

            oss
                << "var params = {"
                << " trackId :\"" << trackId.toString() << "\","
                << " nativeResource: \"" << nativeResource << "\","
                << " transcodingResource: \"" << transcodingResource << "\","
                << " duration: " << std::chrono::duration_cast<std::chrono::duration<float>>(track->getDuration()).count() << ","
                << " replayGain: " << replayGain << ","
                << " title: \"" << core::stringUtils::jsEscape(displayTitle) << "\","
                << " artist: \"" << (!artistDisplayInfo.displayName.empty() ? core::stringUtils::jsEscape(track->getArtistDisplayName()) : "") << "\","
                << " release: \"" << (release ? core::stringUtils::jsEscape(release->getName()) : "") << "\",";

            db::ArtworkId artworkId{ track->getPreferredMediaArtworkId() };
            if (!artworkId.isValid())
                artworkId = track->getPreferredArtworkId();
            if (artworkId.isValid())
            {
                // Potential issue: If the image is really not here, we fall back on a default svg image: the provided type does not match, so we don't put type here
                // Another solution would be to test the image presence and put type accordingly
                oss << " artwork: ["
                    << "   { src: \"" << LmsApp->getArtworkResource()->getArtworkUrl(artworkId, ArtworkResource::DefaultArtworkType::Track, ArtworkResource::Size::Small) << "\", sizes: \"128x128\" },"
                    << "   { src: \"" << LmsApp->getArtworkResource()->getArtworkUrl(artworkId, ArtworkResource::DefaultArtworkType::Track, ArtworkResource::Size::Large) << "\", sizes: \"512x512\" },"
                    << " ]";
            }
            else
            {
                oss << " artwork: ["
                    << "   { src: \"" << LmsApp->getArtworkResource()->getDefaultArtworkUrl(ArtworkResource::DefaultArtworkType::Track) << "\", type: \"image/svg+xml\" },"
                    << " ]";
            }
            oss << "};";

            // Update 'sizes' above to match this:
            static_assert(static_cast<std::underlying_type_t<ArtworkResource::Size>>(ArtworkResource::Size::Small) == 128);
            static_assert(static_cast<std::underlying_type_t<ArtworkResource::Size>>(ArtworkResource::Size::Large) == 512);
            oss << jsRef() + ".mediaplayer.loadTrack(params, " << (play ? "true" : "false") << ")"; // true to autoplay

            _title->setTextFormat(Wt::TextFormat::Plain);
            _title->setText(Wt::WString::fromUTF8(displayTitle));

            _artists->clear();
            _artists->addWidget(utils::createArtistsAnchors(artistDisplayInfo));

            bool needSeparator{ !artistDisplayInfo.displayName.empty() };

            if (release)
            {
                _release->setTextFormat(Wt::TextFormat::Plain);
                _release->setText(Wt::WString::fromUTF8(std::string{ release->getName() }));
                _release->setLink(utils::createReleaseLink(*release));
            }
            else
            {
                _release->setText("");
                _release->setLink({});
                needSeparator = false;
            }

            if (needSeparator)
                _separator->setText(" — ");
            else
                _separator->setText("");
        }

        LMS_LOG(UI, DEBUG, "Running js = '" << oss.str() << "'");
        doJavaScript(oss.str());

        _trackIdLoaded = trackId;
        trackLoaded.emit(*_trackIdLoaded);
    }

    void MediaPlayer::stop()
    {
        doJavaScript(jsRef() + ".mediaplayer.stop()");
    }

    void MediaPlayer::setSettings(const Settings& settings)
    {
        // Pushing them restarts the current stream
        const bool transcodingChanged{ !_settings || _settings->transcoding != settings.transcoding };

        _settings = settings;
        if (transcodingChanged)
            pushTranscodingSettingsToJs(settings.transcoding);

        LmsApp->getWebStorage().setItem(settingsStorageKey, settingsToJSString(settings));

        settingsChanged.emit();
    }

    void MediaPlayer::setReplayGain(float replayGain)
    {
        doJavaScript(jsRef() + ".mediaplayer.setReplayGain(" + std::to_string(replayGain) + ")");
    }

    void MediaPlayer::pushTranscodingSettingsToJs(const Settings::Transcoding& transcoding)
    {
        std::ostringstream oss;
        oss << jsRef() + ".mediaplayer.setTranscodingSettings(" << transcodingSettingsToJSString(transcoding)
            << ", \"";
        core::stringUtils::writeJSEscapedString(oss, transcodingActiveLabel(transcoding).toUTF8());
        oss << "\")";

        LMS_LOG(UI, DEBUG, "Running js = '" << oss.str() << "'");
        doJavaScript(oss.str());
    }

    void MediaPlayer::onPlayQueueUpdated(std::size_t trackCount)
    {
        _playQueue->setText(Wt::WString::tr("Lms.MediaPlayer.template.playqueue-btn").arg(trackCount));
    }

} // namespace lms::ui
