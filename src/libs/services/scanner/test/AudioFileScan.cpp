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

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "audio/IAudioFileInfo.hpp"
#include "audio/IAudioFileInfoParser.hpp"
#include "audio/IImageReader.hpp"
#include "database/IDb.hpp"
#include "database/ISession.hpp"
#include "database/objects/Genre.hpp"
#include "database/objects/MediaLibrary.hpp"
#include "database/objects/Release.hpp"
#include "database/objects/Track.hpp"

#include "TmpDatabase.hpp"

#include "ScannerSettings.hpp"
#include "TestTagReader.hpp"
#include "scanners/FileToScan.hpp"
#include "scanners/IFileScanOperation.hpp"
#include "scanners/audiofile/AudioFileScanOperation.hpp"
#include "scanners/audiofile/TrackMetadataParser.hpp"

namespace lms::scanner::tests
{
    namespace
    {
        class NoImageReader final : public audio::IImageReader
        {
            void visitImages(const ImageVisitor&) const override {}
        };

        class TestAudioFileInfo final : public audio::IAudioFileInfo
        {
        public:
            TestAudioFileInfo(TestTagReader::Tags&& tags)
                : _tagReader{ std::move(tags) }
            {
            }

        private:
            const audio::AudioProperties* getAudioProperties() const override { return &_audioProperties; }
            std::optional<audio::AudioPropertiesError> getAudioPropertiesError() const override { return std::nullopt; }
            const audio::IImageReader* getImageReader() const override { return &_imageReader; }
            const audio::ITagReader* getTagReader() const override { return &_tagReader; }

            const audio::AudioProperties _audioProperties{ .container = core::media::Container::FLAC, .codec = core::media::Codec::FLAC, .duration = std::chrono::seconds{ 60 }, .bitrate = std::nullopt, .channelCount = 2, .sampleRate = 44100, .bitsPerSample = 16 };
            const NoImageReader _imageReader;
            const TestTagReader _tagReader;
        };

        class TestAudioFileInfoParser final : public audio::IAudioFileInfoParser
        {
        public:
            TestAudioFileInfoParser(const TestTagReader::Tags& tags)
                : _tags{ tags }
            {
            }

        private:
            std::unique_ptr<audio::IAudioFileInfo> parse(const std::filesystem::path&, const audio::AudioFileInfoParseOptions&) const override
            {
                return std::make_unique<TestAudioFileInfo>(TestTagReader::Tags{ _tags });
            }

            std::span<const std::filesystem::path> getSupportedExtensions() const override { return {}; }

            const TestTagReader::Tags _tags;
        };

        class AudioFileScan : public ::testing::Test
        {
        protected:
            AudioFileScan()
            {
                _tmpDb.createTablesAndIndexes();

                auto transaction{ session.createWriteTransaction() };
                _mediaLibraryId = db::MediaLibrary::create(session, "Test", rootDirectory).getId();
            }

            void scanFile(const std::filesystem::path& relativePath, const TestTagReader::Tags& tags)
            {
                const TestAudioFileInfoParser parser{ tags };
                const TrackMetadataParser metadataParser;
                const ScannerSettings settings;
                AudioFileScanOperation scanOperation{ FileToScan{ .filePath = rootDirectory / relativePath, .mediaLibrary = MediaLibraryInfo{ .id = _mediaLibraryId, .rootDirectory = rootDirectory }, .lastWriteTime = {}, .fileSize = 0 },
                                                      _tmpDb.getDb(),
                                                      settings,
                                                      parser,
                                                      audio::AudioFileInfoParseOptions::AudioPropertiesReadStyle::Fast,
                                                      metadataParser };

                IFileScanOperation& operation{ scanOperation };
                operation.scan();
                ASSERT_TRUE(operation.getErrors().empty());

                auto transaction{ session.createWriteTransaction() };
                operation.processResult();
            }

        private:
            db::tests::TmpDatabase _tmpDb;
            db::MediaLibraryId _mediaLibraryId;

        protected:
            db::ISession& session{ _tmpDb.getDb().getTLSSession() };
            const std::filesystem::path rootDirectory{ "/music" };
        };
    } // namespace

    TEST_F(AudioFileScan, labelSpelledDifferentlyByAnotherRelease)
    {
        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } }, { audio::TagType::RecordLabel, { "ECM Records" } } });
        scanFile("B/1.flac", { { audio::TagType::Album, { "B" } }, { audio::TagType::RecordLabel, { "ECM records" } } });
        scanFile("B/2.flac", { { audio::TagType::Album, { "B" } }, { audio::TagType::RecordLabel, { "ECM records" } } });

        auto transaction{ session.createReadTransaction() };
        EXPECT_EQ(db::Release::getCount(session), 2);
        EXPECT_EQ(db::Label::getCount(session), 1);
        EXPECT_EQ(db::Label::findByFoldedName(session, "ECM Records")->getName(), "ECM records");
    }

    TEST_F(AudioFileScan, labelSpelledTwiceInSameFile)
    {
        scanFile("B/1.flac", { { audio::TagType::Album, { "B" } }, { audio::TagType::RecordLabel, { "ECM", "ecm" } } });
        scanFile("B/2.flac", { { audio::TagType::Album, { "B" } }, { audio::TagType::RecordLabel, { "ECM", "ecm" } } });

        auto transaction{ session.createReadTransaction() };
        EXPECT_EQ(db::Release::getCount(session), 1);
        EXPECT_EQ(db::Label::findByFoldedName(session, "ECM")->getName(), "ECM");
    }

    TEST_F(AudioFileScan, spellingFixed)
    {
        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } }, { audio::TagType::Genre, { "rock" } }, { audio::TagType::RecordLabel, { "ecm" } }, { audio::TagType::ReleaseType, { "ALBUM" } } });
        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } }, { audio::TagType::Genre, { "Rock" } }, { audio::TagType::RecordLabel, { "ECM" } }, { audio::TagType::ReleaseType, { "Album" } } });

        auto transaction{ session.createReadTransaction() };
        EXPECT_EQ(db::Release::getCount(session), 1);
        EXPECT_EQ(db::Genre::findByFoldedName(session, "rock")->getName(), "Rock");
        EXPECT_EQ(db::Label::findByFoldedName(session, "ecm")->getName(), "ECM");
        EXPECT_EQ(db::ReleaseType::findByFoldedName(session, "album")->getName(), "Album");
    }

    TEST_F(AudioFileScan, genreSource)
    {
        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } } });

        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<db::Track> track{ db::Track::findByPath(session, rootDirectory / "A/1.flac") };
            db::Track::setGenres(session, track->getId(), std::array{ db::Genre::create(session, "Rock").getId() });
            track->setGenreSource(db::GenreSource::MusicNN);
            db::Track::update(session, *track);
        }

        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } } });
        {
            auto transaction{ session.createReadTransaction() };
            const std::optional<db::Track> track{ db::Track::findByPath(session, rootDirectory / "A/1.flac") };
            EXPECT_EQ(track->getGenreSource(), db::GenreSource::MusicNN);
            EXPECT_EQ(db::Genre::findIds(session, db::Genre::FindParameters{}.setTrack(track->getId())), std::vector{ db::Genre::findByFoldedName(session, "Rock")->getId() });
        }

        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } }, { audio::TagType::Genre, { "Jazz" } } });
        {
            auto transaction{ session.createReadTransaction() };
            const std::optional<db::Track> track{ db::Track::findByPath(session, rootDirectory / "A/1.flac") };
            EXPECT_EQ(track->getGenreSource(), db::GenreSource::FileTags);
            EXPECT_EQ(db::Genre::findIds(session, db::Genre::FindParameters{}.setTrack(track->getId())), std::vector{ db::Genre::findByFoldedName(session, "Jazz")->getId() });
        }

        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } } });
        {
            auto transaction{ session.createReadTransaction() };
            const std::optional<db::Track> track{ db::Track::findByPath(session, rootDirectory / "A/1.flac") };
            EXPECT_EQ(track->getGenreSource(), db::GenreSource::None);
            EXPECT_TRUE(db::Genre::findIds(session, db::Genre::FindParameters{}.setTrack(track->getId())).empty());
        }
    }

    TEST_F(AudioFileScan, releaseTypeOrderChanged)
    {
        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } }, { audio::TagType::ReleaseType, { "live", "album" } } });
        scanFile("A/1.flac", { { audio::TagType::Album, { "A" } }, { audio::TagType::ReleaseType, { "album", "live" } } });

        auto transaction{ session.createReadTransaction() };
        std::vector<std::string> releaseTypes;
        db::ReleaseType::find(session, db::Track::findByPath(session, rootDirectory / "A/1.flac")->getReleaseId(), [&](const db::ReleaseType& releaseType) {
            releaseTypes.emplace_back(releaseType.getName());
        });
        EXPECT_EQ(releaseTypes, (std::vector<std::string>{ "album", "live" }));
    }
} // namespace lms::scanner::tests
