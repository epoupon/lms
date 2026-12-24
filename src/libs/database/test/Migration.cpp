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

#include <functional>
#include <map>

#include "core/String.hpp"
#include "core/UUID.hpp"

#include "database/objects/Artist.hpp"
#include "database/objects/ArtistFeedback.hpp"
#include "database/objects/ArtistFeedbackBackendSync.hpp"
#include "database/objects/ArtistInfo.hpp"
#include "database/objects/AuthToken.hpp"
#include "database/objects/Directory.hpp"
#include "database/objects/Image.hpp"
#include "database/objects/ListenBackendSync.hpp"
#include "database/objects/Medium.hpp"
#include "database/objects/PlayListFile.hpp"
#include "database/objects/PlayQueue.hpp"
#include "database/objects/Podcast.hpp"
#include "database/objects/PodcastEpisode.hpp"
#include "database/objects/RatedArtist.hpp"
#include "database/objects/RatedRelease.hpp"
#include "database/objects/RatedTrack.hpp"
#include "database/objects/ReleaseArtistLink.hpp"
#include "database/objects/ReleaseFeedback.hpp"
#include "database/objects/ReleaseFeedbackBackendSync.hpp"
#include "database/objects/ScanSettings.hpp"
#include "database/objects/ServerInfo.hpp"
#include "database/objects/TrackArtistLink.hpp"
#include "database/objects/TrackEmbeddedImage.hpp"
#include "database/objects/TrackEmbeddedImageLink.hpp"
#include "database/objects/TrackFeedback.hpp"
#include "database/objects/TrackFeedbackBackendSync.hpp"
#include "database/objects/TrackLyrics.hpp"
#include "database/objects/UIState.hpp"
#include "database/objects/User.hpp"

#include "Common.hpp"
#include "Migration.hpp"
#include "Session.hpp"
#include "Utils.hpp"

namespace lms::db::tests
{
    namespace
    {
        void executeStatements(db::ISession& session, std::string_view statements)
        {
            for (std::string_view statement : core::stringUtils::splitString(statements, ';'))
            {
                statement = core::stringUtils::stringTrim(statement, " \t\r\n");
                if (!statement.empty())
                    executeStatement(session, statement);
            }
        }

        template<typename T>
        T querySingleValue(db::ISession& session, std::string_view query)
        {
            return utils::fetchQuerySingleResult(getDboSession(session)->query<T>(std::string{ query }));
        }

        // Each side is written against the schema of its own version, as the code only maps the latest schema
        struct MigrationStepTest
        {
            std::string_view statementsBefore;
            std::function<void(db::ISession&)> checksAfter; // raw SQL only
        };
    } // namespace

    TEST(Database, migration)
    {
        TmpDatabase tmpDatabase;

        auto& db{ tmpDatabase.getDb() };

        // Create tables and indexes as they were in version 33:
        const std::string_view schemaV33{ R"(
CREATE TABLE IF NOT EXISTS "cluster_type" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "scan_settings_id" bigint,
  constraint "fk_cluster_type_scan_settings" foreign key ("scan_settings_id") references "scan_settings" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "version_info" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "db_version" integer not null
);
CREATE TABLE IF NOT EXISTS "scan_settings" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "media_directory" text not null,
  "start_time" integer,
  "update_period" integer not null,
  "audio_file_extensions" text not null,
  "similarity_engine_type" integer not null
);
CREATE TABLE IF NOT EXISTS "track_features" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "data" text not null,
  "track_id" bigint,
  constraint "fk_track_features_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "tracklist_entry" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "track_id" bigint,
  "tracklist_id" bigint, date_time TEXT,
  constraint "fk_tracklist_entry_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_tracklist_entry_tracklist" foreign key ("tracklist_id") references "tracklist" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "track_artist_link" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "type" integer not null,
  "name" integer not null,
  "track_id" bigint,
  "artist_id" bigint,
  constraint "fk_track_artist_link_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_artist_link_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "artist" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "sort_name" text not null,
  "mbid" text not null
);
CREATE TABLE IF NOT EXISTS "cluster" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "cluster_type_id" bigint,
  constraint "fk_cluster_cluster_type" foreign key ("cluster_type_id") references "cluster_type" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "auth_token" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "value" text not null,
  "expiry" text,
  "user_id" bigint,
  constraint "fk_auth_token_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "tracklist" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "type" integer not null,
  "public" boolean not null,
  "user_id" bigint,
  constraint "fk_tracklist_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "track_cluster" (
  "track_id" bigint,
  "cluster_id" bigint,
  primary key ("track_id", "cluster_id"),
  constraint "fk_track_cluster_key1" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_cluster_key2" foreign key ("cluster_id") references "cluster" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "track_bookmark" (
        "id" integer primary key autoincrement,
        "version" integer not null,
        "offset" integer,
        "comment" text not null,
        "track_id" bigint,
        "user_id" bigint,
        constraint "fk_track_bookmark_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
        constraint "fk_track_bookmark_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "release" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "mbid" text not null
);
CREATE INDEX "track_cluster_track" on "track_cluster" ("track_id");
CREATE INDEX "track_cluster_cluster" on "track_cluster" ("cluster_id");
CREATE INDEX artist_name_idx ON artist(name);
CREATE INDEX artist_sort_name_nocase_idx ON artist(sort_name COLLATE NOCASE);
CREATE INDEX artist_mbid_idx ON artist(mbid);
CREATE INDEX auth_token_user_idx ON auth_token(user_id);
CREATE INDEX auth_token_expiry_idx ON auth_token(expiry);
CREATE INDEX auth_token_value_idx ON auth_token(value);
CREATE INDEX cluster_name_idx ON cluster(name);
CREATE INDEX cluster_cluster_type_idx ON cluster(cluster_type_id);
CREATE INDEX cluster_type_name_idx ON cluster_type(name);
CREATE INDEX tracklist_name_idx ON tracklist(name);
CREATE INDEX tracklist_user_idx ON tracklist(user_id);
CREATE INDEX track_features_track_idx ON track_features(track_id);
CREATE INDEX track_artist_link_artist_idx ON track_artist_link(artist_id);
CREATE INDEX track_artist_link_name_idx ON track_artist_link(name);
CREATE INDEX track_artist_link_track_idx ON track_artist_link(track_id);
CREATE INDEX track_artist_link_type_idx ON track_artist_link(type);
CREATE INDEX track_bookmark_track_idx ON track_bookmark(track_id);
CREATE INDEX track_bookmark_user_idx ON track_bookmark(user_id);
CREATE INDEX track_bookmark_user_track_idx ON track_bookmark(user_id,track_id);
CREATE INDEX release_name_idx ON release(name);
CREATE INDEX release_name_nocase_idx ON release(name COLLATE NOCASE);
CREATE INDEX release_mbid_idx ON release(mbid);
CREATE INDEX tracklist_entry_track_idx ON tracklist_entry(track_id);
CREATE TABLE IF NOT EXISTS "user" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "type" integer not null,
  "login_name" text not null,
  "password_salt" text not null,
  "password_hash" text not null,
  "last_login" text,
  "subsonic_transcode_enable" boolean not null,
  "subsonic_transcode_format" integer not null,
  "subsonic_transcode_bitrate" integer not null,
  "subsonic_artist_list_mode" integer not null,
  "ui_theme" integer not null,
  "cur_playing_track_pos" integer not null,
  "repeat_all" boolean not null,
  "radio" boolean not null
, listenbrainz_token TEXT, scrobbler INTEGER NOT NULL DEFAULT(0));
CREATE TABLE IF NOT EXISTS "track" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "track_number" integer not null,
  "disc_number" integer not null,
  "name" text not null,
  "duration" integer,
  "date" integer text,
  "original_date" integer text,
  "file_path" text not null,
  "file_last_write" text,
  "file_added" text,
  "has_cover" boolean not null,
  "mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "release_id" bigint, total_disc INTEGER NOT NULL DEFAULT(0), total_track INTEGER NOT NULL DEFAULT(0), track_replay_gain REAL, release_replay_gain REAL, disc_subtitle TEXT NOT NULL DEFAULT '', recording_mbid TEXT,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred
);
CREATE INDEX track_file_last_write_idx ON track(file_last_write);
CREATE INDEX track_path_idx ON track(file_path);
CREATE INDEX track_name_idx ON track(name);
CREATE INDEX track_name_nocase_idx ON track(name COLLATE NOCASE);
CREATE INDEX track_mbid_idx ON track(mbid);
CREATE INDEX track_recording_mbid_idx ON track(recording_mbid);
CREATE INDEX track_release_idx ON track(release_id);
CREATE INDEX track_date_idx ON track(date);
CREATE INDEX track_original_date_idx ON track(original_date);
CREATE TABLE IF NOT EXISTS "starred_artist" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scrobbler" integer not null,
  "date_time" text,
  "artist_id" bigint,
  "user_id" bigint,
  constraint "fk_starred_artist_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_starred_artist_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "starred_release" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scrobbler" integer not null,
  "date_time" text,
  "release_id" bigint,
  "user_id" bigint,
  constraint "fk_starred_release_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_starred_release_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "starred_track" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scrobbler" integer not null,
  "date_time" text,
  "track_id" bigint,
  "user_id" bigint,
  constraint "fk_starred_track_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_starred_track_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE TABLE IF NOT EXISTS "listen" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "date_time" text,
  "scrobbler" integer not null,
  "scrobbling_state" integer not null,
  "track_id" bigint,
  "user_id" bigint,
  constraint "fk_listen_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_listen_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
);
CREATE INDEX listen_scrobbler_idx ON listen(scrobbler);
CREATE INDEX listen_user_scrobbler_idx ON listen(user_id,scrobbler);
CREATE INDEX starred_artist_user_scrobbler_idx ON starred_artist(user_id,scrobbler);
CREATE INDEX starred_release_user_scrobbler_idx ON starred_release(user_id,scrobbler);
CREATE INDEX starred_track_user_scrobbler_idx ON starred_track(user_id,scrobbler);)" };

        const std::string_view createDummyData{ R"(
-- Inserting artists (Artist A has a valid UUID MBID to verify round-trip through migration)
INSERT INTO artist (version, name, sort_name, mbid) VALUES
(1, 'Artist A', 'Artist A', '550e8400-e29b-41d4-a716-446655440000'),
(2, 'Artist B', 'Artist B', 'mbid_artist_b'),
(3, 'Björk', 'Björk', 'mbid_artist_bjork');

-- Inserting releases (Release X has a valid UUID MBID to verify round-trip through migration)
INSERT INTO release (version, name, mbid) VALUES
(1, 'Release X', '6ba7b810-9dad-11d1-80b4-00c04fd430c8'),
(2, 'Release Y', 'mbid_release_y');

-- Inserting tracks without any associated artists or releases (Orphan Tracks)
INSERT INTO track (version, scan_version, track_number, disc_number, name, duration, date, original_date, file_path, file_last_write, file_added, has_cover, mbid, recording_mbid, copyright, copyright_url)
VALUES
(1, 1, 1, 1, 'Orphan Track 1', 180, '2024-05-08', '2024-05-08', '/path/to/orphan_track_1.mp3', '2024-05-08', '2024-05-08', 1, 'mbid_orphan_track_1', 'mbid_recording_orphan_track_1', 'Copyright 2024', 'http://example.com/copyright'),
(2, 1, 2, 1, 'Orphan Track 2', 210, '2024-05-08', '2024-05-08', '/path/to/orphan_track_2.mp3', '2024-05-08', '2024-05-08', 1, 'mbid_orphan_track_2', 'mbid_recording_orphan_track_2', 'Copyright 2024', 'http://example.com/copyright');

-- Inserting tracks with artists but no releases
INSERT INTO track (version, scan_version, track_number, disc_number, name, duration, date, original_date, file_path, file_last_write, file_added, has_cover, mbid, recording_mbid, copyright, copyright_url)
VALUES
(1, 1, 3, 1, 'Track with Artist A', 200, '2024-05-08', '2024-05-08', '/path/to/track_with_artist_a.mp3', '2024-05-08', '2024-05-08', 1, 'mbid_track_with_artist_a', 'mbid_recording_track_with_artist_a', 'Copyright 2024', 'http://example.com/copyright'),
(2, 1, 4, 1, 'Track with Artist B', 220, '2024-05-08', '2024-05-08', '/path/to/track_with_artist_b.mp3', '2024-05-08', '2024-05-08', 1, 'mbid_track_with_artist_b', 'mbid_recording_track_with_artist_b', 'Copyright 2024', 'http://example.com/copyright');

-- Inserting tracks with artists linked
INSERT INTO track_artist_link (version, type, name, track_id, artist_id)
VALUES
(1, 1, 'Artist A', 3, 1),
(2, 1, 'Artist B', 4, 2);

-- Inserting tracks with artists and releases
INSERT INTO track (version, scan_version, track_number, disc_number, name, duration, date, original_date, file_path, file_last_write, file_added, has_cover, mbid, recording_mbid, copyright, copyright_url, release_id, total_disc, total_track, track_replay_gain, release_replay_gain)
VALUES
(1, 1, 5, 1, 'Track with Artist and Release X', 180, '2024-05-08', '2024-05-08', '/path/to/track_with_artist_and_release_x.mp3', '2024-05-08', '2024-05-08', 1, 'mbid_track_with_artist_and_release_x', 'mbid_recording_track_with_artist_and_release_x', 'Copyright 2024', 'http://example.com/copyright', 1, 1, 10, 0, 0),
(1, 1, 6, 1, 'Track with Artist and Release Y', 210, '2024-05-08', '2024-05-08', '/path/to/track_with_artist_and_release_y.mp3', '2024-05-08', '2024-05-08', 1, 'mbid_track_with_artist_and_release_y', 'mbid_recording_track_with_artist_and_release_y', 'Copyright 2024', 'http://example.com/copyright', 1, 1, 10, 0, 0);

-- Inserting tracks with artists and releases linked
INSERT INTO track_artist_link (version, type, name, track_id, artist_id)
VALUES
(1, 1, 'Artist A', 5, 1),
(2, 1, 'Artist B', 6, 2);

-- Inserting users: MyUser used ListenBrainz (scrobbler=1), InternalUser never enabled an external backend (scrobbler=0)
INSERT INTO user (version, type, login_name, password_salt, password_hash, subsonic_transcode_enable, subsonic_transcode_format, subsonic_transcode_bitrate, subsonic_artist_list_mode, ui_theme, cur_playing_track_pos, repeat_all, radio, scrobbler)
VALUES
(1, 0, 'MyUser', 'salt', 'hash', 0, 0, 128000, 0, 0, 0, 0, 0, 1),
(1, 0, 'InternalUser', 'salt', 'hash', 0, 0, 128000, 0, 0, 0, 0, 0, 0);

-- Inserting listens for MyUser (id=1) on Orphan Track 1 (id=1):
-- two rows share the exact same (user, track, date_time) with different scrobbler/scrobbling_state,
-- a third row is at a different date_time
INSERT INTO listen (version, date_time, scrobbler, scrobbling_state, track_id, user_id)
VALUES
(1, '2024-05-08T12:00:00', 0, 1, 1, 1),
(1, '2024-05-08T12:00:00', 1, 0, 1, 1),
(1, '2024-05-08T13:00:00', 1, 1, 1, 1);

-- Inserting starred artist/release/track for MyUser (id=1): one row per backend (Internal=0, ListenBrainz=1)
-- sharing the same (user, object), which must collapse into a single canonical row + one backend_sync row
INSERT INTO starred_artist (version, scrobbler, date_time, artist_id, user_id)
VALUES
(1, 0, '2024-05-08T12:00:00', 1, 1),
(1, 1, '2024-05-08T12:00:00', 1, 1);

INSERT INTO starred_release (version, scrobbler, date_time, release_id, user_id)
VALUES
(1, 0, '2024-05-08T12:00:00', 1, 1),
(1, 1, '2024-05-08T12:00:00', 1, 1);

INSERT INTO starred_track (version, scrobbler, date_time, track_id, user_id)
VALUES
(1, 0, '2024-05-08T12:00:00', 1, 1),
(1, 1, '2024-05-08T12:00:00', 1, 1);)" };

        const std::unique_ptr<ISession> ownedSession{ db.createSession() };
        ISession& session{ *ownedSession };

        {
            auto transaction{ session.createWriteTransaction() };

            executeStatements(session, schemaV33);
            executeStatement(session, "INSERT INTO version_info (version, db_version) VALUES (1, 33)");

            // Insert some base data
            executeStatements(session, createDummyData);
        }

        // Key = version the step migrates from
        const std::map<Version, MigrationStepTest> migrationStepTests{
            { 119,
              { .statementsBefore = R"(
-- Track 1 linked to two mbid-less works with the same name (#905), track 2 to a same-name work of its own
INSERT INTO work (id, version, name, mbid) VALUES
(1, 1, 'Work', NULL),
(2, 1, 'Work', NULL),
(3, 1, 'Work', NULL);
INSERT INTO track_work (work_id, track_id) VALUES
(1, 1),
(2, 1),
(3, 2);
)",
                .checksAfter = [](db::ISession& session) {
                    // duplicated works are removed along with their links, their track is marked for rescan
                    EXPECT_EQ(querySingleValue<int>(session, "SELECT COUNT(*) FROM work WHERE id IN (1, 2)"), 0);
                    EXPECT_EQ(querySingleValue<int>(session, "SELECT COUNT(*) FROM track_work WHERE track_id = 1"), 0);
                    EXPECT_EQ(querySingleValue<int>(session, "SELECT scan_version FROM track WHERE id = 1"), -1);

                    EXPECT_EQ(querySingleValue<int>(session, "SELECT COUNT(*) FROM track_work WHERE track_id = 2 AND work_id = 3"), 1);
                    EXPECT_EQ(querySingleValue<int>(session, "SELECT scan_version FROM track WHERE id = 2"), 1);
                } } },
            { 121, { .statementsBefore = R"(
-- Track 5 (release 1) has both spellings, track 6 (release 1) the duplicated one only
INSERT INTO genre (id, version, name, folded_name) VALUES
(101, 1, 'Électro', 'electro'),
(102, 1, 'electro', 'electro'),
(103, 1, 'Jazz', 'jazz');
INSERT INTO track_genre (track_id, genre_id) VALUES
(5, 101),
(5, 102),
(6, 102),
(6, 103);
INSERT INTO label (id, version, name, folded_name) VALUES
(101, 1, 'ECM', 'ecm'),
(102, 1, 'ecm', 'ecm');
INSERT INTO release_label (label_id, release_id) VALUES
(102, 1);
-- Same names in distinct types are not duplicates
INSERT INTO cluster_type (id, version, name) VALUES
(101, 1, 'TYPE1'),
(102, 1, 'TYPE2');
INSERT INTO cluster (id, version, name, folded_name, cluster_type_id) VALUES
(101, 1, 'Foo', 'foo', 101),
(102, 1, 'foo', 'foo', 101),
(103, 1, 'foo', 'foo', 102);
INSERT INTO track_cluster (track_id, cluster_id) VALUES
(5, 102),
(5, 103);
INSERT INTO artist (id, version, name, folded_name, sort_name, folded_sort_name) VALUES
(101, 1, 'Zoé', 'zoe', '', '');
INSERT INTO track_artist_link (id, version, type, subtype, artist_name, artist_sort_name, artist_mbid_matched, track_id, artist_id) VALUES
(101, 1, 0, '', 'Zoé', '', 0, 5, 101);
)",
                     .checksAfter = [](db::ISession& session) {
                         EXPECT_EQ(querySingleValue<std::string>(session, "SELECT GROUP_CONCAT(id) FROM (SELECT id FROM genre WHERE id > 100 ORDER BY id)"), "101,103");
                         EXPECT_EQ(querySingleValue<std::string>(session, "SELECT GROUP_CONCAT(genre_id) FROM track_genre WHERE track_id = 5"), "101");
                         EXPECT_EQ(querySingleValue<std::string>(session, "SELECT GROUP_CONCAT(genre_id) FROM (SELECT genre_id FROM track_genre WHERE track_id = 6 ORDER BY genre_id)"), "101,103");
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT track_count FROM genre WHERE id = 101"), 2);
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT release_count FROM genre WHERE id = 101"), 1);

                         EXPECT_EQ(querySingleValue<int>(session, "SELECT COUNT(*) FROM label WHERE id = 102"), 0);
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT label_id FROM release_label WHERE release_id = 1"), 101);

                         EXPECT_EQ(querySingleValue<std::string>(session, "SELECT GROUP_CONCAT(id) FROM (SELECT id FROM cluster WHERE id > 100 ORDER BY id)"), "101,103");
                         EXPECT_EQ(querySingleValue<std::string>(session, "SELECT GROUP_CONCAT(cluster_id) FROM (SELECT cluster_id FROM track_cluster WHERE track_id = 5 ORDER BY cluster_id)"), "101,103");

                         EXPECT_EQ(querySingleValue<std::string>(session, "SELECT folded_artist_name FROM track_artist_link WHERE id = 101"), "zoe");
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT COUNT(*) FROM scan_settings WHERE allow_folded_artist_name_merge"), 0);
                     } } },
            { 122, { .statementsBefore = R"(
INSERT INTO scan_settings (id, version, audio_scan_version, update_period, recommendation_engine_type, name) VALUES
(101, 1, 0, 0, 0, 'migration_test');
)",
                     .checksAfter = [](db::ISession& session) {
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT genre_source FROM track WHERE id = 1"), 0);
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT genre_source FROM track WHERE id = 5"), 1);
                         EXPECT_EQ(querySingleValue<int>(session, "SELECT audio_analysis_genre_mode FROM scan_settings WHERE id = 101"), 0);
                     } } },
        };

        // Now perform full migration, step by step
        Session& migrationSession{ static_cast<Session&>(session) };
        while (true)
        {
            Version version{};
            {
                auto transaction{ session.createReadTransaction() };
                version = VersionInfo::get(migrationSession)->getVersion();
            }

            const auto itStepTest{ migrationStepTests.find(version) };
            if (itStepTest != std::cend(migrationStepTests))
            {
                auto transaction{ session.createWriteTransaction() };
                executeStatements(session, itStepTest->second.statementsBefore);
            }

            if (!migration::doDbMigrationStep(migrationSession))
                break;

            if (itStepTest != std::cend(migrationStepTests))
            {
                auto transaction{ session.createReadTransaction() };
                itStepTest->second.checksAfter(session);
            }
        }
        db.prepare(RecommendationEngineType::Clusters);

        // Now perform some dummy finds to ensure all fields are correctly mapped
        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_FALSE(Artist::find(session, ArtistId{}));
            EXPECT_FALSE(ArtistInfo::find(session, ArtistInfoId{}));
            EXPECT_FALSE(AuthToken::find(session, AuthTokenId{}));
            EXPECT_FALSE(Country::find(session, CountryId{}));
            EXPECT_FALSE(Cluster::find(session, ClusterId{}));
            EXPECT_FALSE(ClusterType::find(session, ClusterTypeId{}));
            EXPECT_FALSE(Directory::find(session, DirectoryId{}));
            EXPECT_FALSE(TrackEmbeddedImage::find(session, TrackEmbeddedImageId{}));
            EXPECT_FALSE(TrackEmbeddedImageLink::find(session, TrackEmbeddedImageLinkId{}));
            EXPECT_FALSE(Image::find(session, ImageId{}));
            EXPECT_FALSE(Medium::find(session, MediumId{}));
            EXPECT_FALSE(Label::find(session, LabelId{}));
            EXPECT_FALSE(Listen::find(session, ListenId{}));
            EXPECT_FALSE(PlayListFile::find(session, PlayListFileId{}));
            EXPECT_FALSE(PlayQueue::find(session, PlayQueueId{}));
            EXPECT_FALSE(Podcast::find(session, PodcastId{}));
            EXPECT_FALSE(PodcastEpisode::find(session, PodcastEpisodeId{}));
            EXPECT_FALSE(RatedArtist::find(session, RatedArtistId{}));
            EXPECT_FALSE(RatedRelease::find(session, RatedReleaseId{}));
            EXPECT_FALSE(RatedTrack::find(session, RatedTrackId{}));
            EXPECT_FALSE(Release::find(session, ReleaseId{}));
            EXPECT_FALSE(ReleaseArtistLink::find(session, ReleaseArtistLinkId{}));
            EXPECT_FALSE(ReleaseType::find(session, ReleaseTypeId{}));
            EXPECT_FALSE(ScanSettings::find(session, ScanSettingsId{}));
            EXPECT_NE(ServerInfo::get(session)->getInstanceId(), core::UUID{});
            EXPECT_FALSE(ArtistFeedback::find(session, ArtistFeedbackId{}));
            EXPECT_FALSE(ReleaseFeedback::find(session, ReleaseFeedbackId{}));
            EXPECT_FALSE(TrackFeedback::find(session, TrackFeedbackId{}));
            EXPECT_FALSE(Track::find(session, TrackId{}));
            EXPECT_FALSE(TrackArtistLink::find(session, TrackArtistLinkId{}));
            EXPECT_FALSE(TrackList::find(session, TrackListId{}));
            EXPECT_FALSE(TrackLyrics::find(session, TrackLyricsId{}));
            EXPECT_FALSE(UIState::find(session, UIStateId{}));
            EXPECT_FALSE(User::find(session, UserId{}));

            const auto artistMBID{ core::UUID::fromString("550e8400-e29b-41d4-a716-446655440000") };
            ASSERT_TRUE(artistMBID);
            const auto artist{ Artist::find(session, *artistMBID) };
            ASSERT_TRUE(artist);
            EXPECT_EQ(artist->getMBID(), artistMBID);
            // migrateFromV112: sort names are no longer synthesized from the display name, existing ones are cleared
            EXPECT_TRUE(artist->getSortName().empty());

            // migrateFromV118: existing names are folded
            EXPECT_EQ(Artist::findIds(session, Artist::FindParameters{}.setKeywords({ "bjork" })).size(), 1);

            const auto releaseMBID{ core::UUID::fromString("6ba7b810-9dad-11d1-80b4-00c04fd430c8") };
            ASSERT_TRUE(releaseMBID);
            const auto release{ Release::find(session, *releaseMBID) };
            ASSERT_TRUE(release);
            EXPECT_EQ(release->getMBID(), releaseMBID);
            EXPECT_TRUE(release->getSortName().empty());

            // migrateFromV110: user.scrobbler backfills to a bitmask, Internal (0) becoming an empty set
            const auto myUser{ User::find(session, "MyUser") };
            ASSERT_TRUE(myUser);
            EXPECT_EQ(myUser->getScrobblingBackends().size(), 1);
            EXPECT_TRUE(myUser->getScrobblingBackends().contains(ScrobblingBackend::ListenBrainz));

            const auto internalUser{ User::find(session, "InternalUser") };
            ASSERT_TRUE(internalUser);
            EXPECT_TRUE(internalUser->getScrobblingBackends().empty());

            // migrateFromV110: the two rows sharing (user, track, date_time) across Internal/ListenBrainz collapse into
            // one canonical listen (Internal dropped, since it's implicit) + one ListenBackendSync row; the third row
            // (different date_time) stays a separate canonical listen with its own delivery row
            const auto listens{ Listen::findIds(session, Listen::FindParameters{}.setUser(myUser->getId())) };
            ASSERT_EQ(listens.size(), 2);
            EXPECT_EQ(ListenBackendSync::getCount(session), 2);

            for (const ListenId listenId : listens)
            {
                const std::optional<Listen> listen{ Listen::find(session, listenId) };
                const std::optional<ListenBackendSync> sync{ ListenBackendSync::find(session, listenId, ScrobblingBackend::ListenBrainz) };
                ASSERT_TRUE(sync);

                if (listen->getDateTime() == Wt::WDateTime{ Wt::WDate{ 2024, 5, 8 }, Wt::WTime{ 12, 0, 0 } })
                    EXPECT_EQ(sync->getSyncState(), SyncState::PendingAdd);
                else if (listen->getDateTime() == Wt::WDateTime{ Wt::WDate{ 2024, 5, 8 }, Wt::WTime{ 13, 0, 0 } })
                    EXPECT_EQ(sync->getSyncState(), SyncState::Synchronized);
                else
                    ADD_FAILURE() << "Unexpected listen date_time: " << listen->getDateTime().toString();
            }

            // migrateFromV111: user.feedback_backend backfills to a bitmask, same as scrobbling_backends
            EXPECT_EQ(myUser->getFeedbackBackends().size(), 1);
            EXPECT_TRUE(myUser->getFeedbackBackends().contains(FeedbackBackend::ListenBrainz));
            EXPECT_TRUE(internalUser->getFeedbackBackends().empty());

            // migrateFromV111: the two rows sharing (user, artist/release/track) across Internal/ListenBrainz collapse
            // into one canonical row (Internal dropped) + one *FeedbackBackendSync row; no "hated"/"pending removal"
            // concept existed before this migration, so every collapsed row lands as Loved.
            const auto artistFeedback{ ArtistFeedback::find(session, ArtistId{ 1 }, myUser->getId()) };
            ASSERT_TRUE(artistFeedback);
            EXPECT_EQ(artistFeedback->getValue(), FeedbackValue::Loved);
            EXPECT_EQ(ArtistFeedback::getCount(session), 1);
            EXPECT_EQ(ArtistFeedbackBackendSync::getCount(session), 1);
            EXPECT_TRUE(ArtistFeedbackBackendSync::find(session, artistFeedback->getId(), FeedbackBackend::ListenBrainz));

            const auto releaseFeedback{ ReleaseFeedback::find(session, ReleaseId{ 1 }, myUser->getId()) };
            ASSERT_TRUE(releaseFeedback);
            EXPECT_EQ(releaseFeedback->getValue(), FeedbackValue::Loved);
            EXPECT_EQ(ReleaseFeedback::getCount(session), 1);
            EXPECT_EQ(ReleaseFeedbackBackendSync::getCount(session), 1);
            EXPECT_TRUE(ReleaseFeedbackBackendSync::find(session, releaseFeedback->getId(), FeedbackBackend::ListenBrainz));

            const auto trackFeedback{ TrackFeedback::find(session, TrackId{ 1 }, myUser->getId()) };
            ASSERT_TRUE(trackFeedback);
            EXPECT_EQ(trackFeedback->getValue(), FeedbackValue::Loved);
            EXPECT_EQ(TrackFeedback::getCount(session), 1);
            EXPECT_EQ(TrackFeedbackBackendSync::getCount(session), 1);
            EXPECT_TRUE(TrackFeedbackBackendSync::find(session, trackFeedback->getId(), FeedbackBackend::ListenBrainz));
        }
    }
} // namespace lms::db::tests