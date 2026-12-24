/*
 * Copyright (C) 2020 Emeric Poupon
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

#include "Migration.hpp"

#include <array>

#include <Wt/Dbo/WtSqlTraits.h>

#include "core/Exception.hpp"
#include "core/ILogger.hpp"
#include "core/ITraceLogger.hpp"
#include "core/String.hpp"

#include "database/IdType.hpp"

#include "Db.hpp"
#include "Session.hpp"
#include "Utils.hpp"

namespace lms::db
{
    namespace
    {
        static constexpr Version LMS_DATABASE_VERSION{ 123 };
    }

    VersionInfo::VersionInfo()
        : _version{ LMS_DATABASE_VERSION }
    {
    }

    VersionInfo::pointer VersionInfo::getOrCreate(Session& session)
    {
        checkWriteTransaction(session);

        pointer versionInfo{ utils::fetchQuerySingleResult(session.getDboSession()->find<VersionInfo>()) };
        if (!versionInfo)
            return session.getDboSession()->add(std::make_unique<VersionInfo>());

        return versionInfo;
    }

    VersionInfo::pointer VersionInfo::get(Session& session)
    {
        checkReadTransaction(session);

        return utils::fetchQuerySingleResult(session.getDboSession()->find<VersionInfo>());
    }
} // namespace lms::db

namespace lms::db::migration
{
    class ScopedNoForeignKeys
    {
    public:
        ScopedNoForeignKeys(Db& db)
            : _db{ db }
        {
            _db.executeOutsideTransaction("PRAGMA foreign_keys=OFF");
        }
        ~ScopedNoForeignKeys()
        {
            _db.executeOutsideTransaction("PRAGMA foreign_keys=ON");
        }

    private:
        ScopedNoForeignKeys(const ScopedNoForeignKeys&) = delete;
        ScopedNoForeignKeys(ScopedNoForeignKeys&&) = delete;
        ScopedNoForeignKeys& operator=(const ScopedNoForeignKeys&) = delete;
        ScopedNoForeignKeys& operator=(ScopedNoForeignKeys&&) = delete;

        Db& _db;
    };

    namespace
    {
        void dropIndexes(Session& session)
        {
            LMS_LOG(DB, INFO, "Droping all indexes...");

            // Make sure we remove all the previoulsy created index, the createIndexesIfNeeded will recreate them all
            std::vector<std::string> indexeNames{ utils::fetchQueryResults(session.getDboSession()->query<std::string>(R"(SELECT name FROM sqlite_master WHERE type = 'index' AND name LIKE '%_idx')")) };
            for (const auto& indexName : indexeNames)
                utils::executeCommand(*session.getDboSession(), "DROP INDEX " + indexName);

            LMS_LOG(DB, INFO, "Indexes dropped!");
        }

        void migrateFromV33(Session& session)
        {
            // remove name from track_artist_link
            // Drop Auth mode
            utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "track_artist_link_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "type" integer not null,
  "track_id" bigint,
  "artist_id" bigint,
  constraint "fk_track_artist_link_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_artist_link_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred
);
))");
            utils::executeCommand(*session.getDboSession(), "INSERT INTO track_artist_link_backup SELECT id, version, type, track_id, artist_id FROM track_artist_link");
            utils::executeCommand(*session.getDboSession(), "DROP TABLE track_artist_link");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_artist_link_backup RENAME TO track_artist_link");
        }

        void migrateFromV34(Session& session)
        {
            // Add scrobbling state
            // By default, everything needs to be sent
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_artist ADD scrobbling_state INTEGER NOT NULL DEFAULT(" + std::to_string(static_cast<int>(/*ScrobblingState::PendingAdd*/ 0)) + ")");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_release ADD scrobbling_state INTEGER NOT NULL DEFAULT(" + std::to_string(static_cast<int>(/*ScrobblingState::PendingAdd*/ 0)) + ")");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_track ADD scrobbling_state INTEGER NOT NULL DEFAULT(" + std::to_string(static_cast<int>(/*ScrobblingState::PendingAdd*/ 0)) + ")");
        }

        void migrateFromV35(Session& session)
        {
            // Add creattion/last modif date time for tracklists
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE tracklist ADD creation_date_time TEXT");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE tracklist ADD last_modified_date_time TEXT");
        }

        void migrateFromV36(Session& session)
        {
            // Increased precision for track durations (now in milliseconds instead of secodns)
            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV37(Session& session)
        {
            // Support Performer tags (via subtypes)
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_artist_link ADD subtype TEXT");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV38(Session& session)
        {
            // migrate release-specific tags from Track to Release
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD total_disc INTEGER");

            utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "track_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "track_number" integer,
  "disc_number" integer,
  "total_track" integer,
  "disc_subtitle" text not null,
  "name" text not null,
  "duration" integer,
  "date" text,
  "original_date" text,
  "file_path" text not null,
  "file_last_write" text,
  "file_added" text,
  "has_cover" boolean not null,
  "mbid" text not null,
  "recording_mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "track_replay_gain" real,
  "release_replay_gain" real,
  "release_id" bigint,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred
);
))");
            utils::executeCommand(*session.getDboSession(), "INSERT INTO track_backup SELECT id, version, scan_version, track_number, disc_number, total_track, disc_subtitle, name, duration, date, original_date, file_path, file_last_write, file_added, has_cover, mbid, recording_mbid, copyright, copyright_url, track_replay_gain, release_replay_gain, release_id FROM track");
            utils::executeCommand(*session.getDboSession(), "DROP TABLE track");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_backup RENAME TO track");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV39(Session& session)
        {
            // add release type
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD primary_type INTEGER");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD secondary_types INTEGER");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV40(Session& session)
        {
            // add artist_display_name in Release and Track
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD artist_display_name TEXT NOT NULL DEFAULT ''");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD artist_display_name TEXT NOT NULL DEFAULT ''");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV41(Session& session)
        {
            // add artist_display_name in Release and Track
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE user RENAME COLUMN subsonic_transcode_format TO subsonic_default_transcode_format");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE user RENAME COLUMN subsonic_transcode_bitrate TO subsonic_default_transcode_bitrate");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE user DROP COLUMN subsonic_transcode_enable");
        }

        void migrateFromV42(Session& session)
        {
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS listen_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS listen_user_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS listen_user_track_scrobbler_date_time_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS starred_artist_user_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS starred_artist_artist_user_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS starred_release_user_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS starred_release_release_user_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS starred_track_user_scrobbler_idx");
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS starred_track_track_user_scrobbler_idx");

            // New feedback service that now handles the star/unstar stuff (that was previously handled by the scrobbling service)
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE user RENAME COLUMN scrobbler TO scrobbling_backend");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE user ADD feedback_backend INTEGER");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE listen RENAME COLUMN scrobbler TO backend");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE listen RENAME COLUMN scrobbling_state TO sync_state");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_artist RENAME COLUMN scrobbler TO backend");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_artist RENAME COLUMN scrobbling_state TO sync_state");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_release RENAME COLUMN scrobbler TO backend");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_release RENAME COLUMN scrobbling_state TO sync_state");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_track RENAME COLUMN scrobbler TO backend");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE starred_track RENAME COLUMN scrobbling_state TO sync_state");

            utils::executeCommand(*session.getDboSession(), "UPDATE user SET feedback_backend = scrobbling_backend");
        }

        void migrateFromV43(Session& session)
        {
            // add counts in genre table
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE cluster ADD track_count INTEGER");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE cluster ADD release_count INTEGER");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV44(Session& session)
        {
            // add bitrate
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD bitrate INTEGER NOT NULL DEFAULT 0");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV45(Session& session)
        {
            // add subsonic_enable_transcoding_by_default, default is disabled
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE user ADD subsonic_enable_transcoding_by_default INTEGER NOT NULL DEFAULT(" + std::to_string(static_cast<int>(/*User::defaultSubsonicEnableTranscodingByDefault*/ 0)) + ")");
        }

        void migrateFromV46(Session& session)
        {
            // add extra tags to parse
            utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "cluster_type_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null
);)");
            utils::executeCommand(*session.getDboSession(), "INSERT INTO cluster_type_backup SELECT id, version, name FROM cluster_type");
            utils::executeCommand(*session.getDboSession(), "DROP TABLE cluster_type");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE cluster_type_backup RENAME TO cluster_type");

            utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN extra_tags_to_scan TEXT");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV47(Session& session)
        {
            // release type, new way
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release DROP primary_type");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release DROP secondary_types");

            utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "release_type" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null))");

            utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "release_release_type" (
  "release_type_id" bigint,
  "release_id" bigint,
  primary key ("release_type_id", "release_id"),
  constraint "fk_release_release_type_key1" foreign key ("release_type_id") references "release_type" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_release_release_type_key2" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred
))");
            utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "release_release_type_release_type" on "release_release_type" ("release_type_id"))");
            utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "release_release_type_release" on "release_release_type" ("release_id"))");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV48(Session& session)
        {
            // Regression for the extra tags not being parsed
            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV49(Session& session)
        {
            // Add year / originalYear fields, as date / originalDate are not enough (we don't want a wrong date but year or nothing)
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD year INTEGER");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD original_year INTEGER");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV50(Session& session)
        {
            // MediaLibrary support
            utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "media_library" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "path" text not null,
  "name" text not null
))");

            const int scanSettingsId{ session.getDboSession()->query<int>("SELECT id FROM scan_settings") };

            // Convert the existing media_directory in the scan_settings table to a media_library with id '1'
            utils::executeCommand(*session.getDboSession(), R"(INSERT INTO "media_library" ("id", "version", "path", "name")
SELECT 1, 0, s_s.media_directory, "Main"
FROM scan_settings s_s
WHERE id = ?)",
                                  scanSettingsId);

            // Remove the outdated column in scan_settings
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings DROP media_directory");

            // Add the media_library column in tracks, with id '1'
            utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "track_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "track_number" integer,
  "disc_number" integer,
  "total_track" integer,
  "disc_subtitle" text not null,
  "name" text not null,
  "duration" integer,
  "bitrate" integer not null,
  "date" text,
  "year" integer,
  "original_date" text,
  "original_year" integer,
  "file_path" text not null,
  "file_last_write" text,
  "file_added" text,
  "has_cover" boolean not null,
  "mbid" text not null,
  "recording_mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "track_replay_gain" real,
  "release_replay_gain" real,
  "artist_display_name" text not null,
  "release_id" bigint,
  "media_library_id" bigint,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred
))");

            // Migrate data, with the new media_library_id field set to 1
            utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_backup 
SELECT
 id,
 version,
 scan_version,
 track_number,
 disc_number,
 total_track,
 disc_subtitle,
 name,
 duration,
 COALESCE(bitrate, 0),
 date,
 year,
 original_date,
 original_year,
 file_path,
 file_last_write,
 file_added,
 has_cover,
 mbid,
 recording_mbid,
 copyright,
 copyright_url,
 track_replay_gain,
 release_replay_gain,
 artist_display_name,
 release_id,
 1
 FROM track)");
            utils::executeCommand(*session.getDboSession(), "DROP TABLE track");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_backup RENAME TO track");
        }

        void migrateFromV51(Session& session)
        {
            // Add custom artist tag delimiters, no need to rescan since it has no effect when empty
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD artist_tag_delimiters TEXT NOT NULL DEFAULT ''");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD default_tag_delimiters TEXT NOT NULL DEFAULT ''");
        }

        void migrateFromV52(Session& session)
        {
            // Add sort name for releases
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD sort_name TEXT NOT NULL DEFAULT ''");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV53(Session& session)
        {
            // Add release group mbid
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD group_mbid TEXT NOT NULL DEFAULT ''");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV54(Session& session)
        {
            // Add file size + relative file path
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track RENAME COLUMN file_path TO absolute_file_path");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD file_size BIGINT NOT NULL DEFAULT(0)");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD relative_file_path TEXT NOT NULL DEFAULT ''");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV55(Session& session)
        {
            // Add bitsPerSample, channelCount and sampleRate
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD bits_per_sample INTEGER NOT NULL DEFAULT(0)");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD channel_count INTEGER NOT NULL DEFAULT(0)");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD sample_rate INTEGER NOT NULL DEFAULT(0)");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV56(Session& session)
        {
            // Make sure we remove all the previoulsy created index, the createIndexesIfNeeded will recreate them all
            dropIndexes(session);
        }

        void migrateFromV57(Session& session)
        {
            // useless index, may have been already removed in the previous step
            utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS cluster_name_idx");
        }

        void migrateFromV58(Session& session)
        {
            // DSF support
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_file_extensions = audio_file_extensions || ' .dsf'");
        }

        void migrateFromV59(Session& session)
        {
            // Dedicated image table
            utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "image" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "path" text not null,
  "stem" text not null,
  "file_last_write" text,
  "file_size" integer not null,
  "width" integer not null,
  "height" integer not null,
  "artist_id" bigint,
  constraint "fk_image_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred
))");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

        void migrateFromV60(Session& session)
        {
            // Dedicated directory table
            utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "directory" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_path" text not null,
  "name" text not null,
  "parent_directory_id" bigint,
  constraint "fk_directory_directory" foreign key ("parent_directory_id") references "directory" ("id") on delete cascade deferrable initially deferred
))");

            // Add a ref in track, need to recreate a new table
            utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "track_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "track_number" integer,
  "disc_number" integer,
  "total_track" integer,
  "disc_subtitle" text not null,
  "name" text not null,
  "duration" integer,
  "bitrate" integer not null,
  "bits_per_sample" integer not null,
  "channel_count" integer not null,
  "sample_rate" integer not null,
  "date" text,
  "year" integer,
  "original_date" text,
  "original_year" integer,
  "absolute_file_path" text not null,
  "relative_file_path" text not null,
  "file_size" bigint not null,
  "file_last_write" text,
  "file_added" text,
  "has_cover" boolean not null,
  "mbid" text not null,
  "recording_mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "track_replay_gain" real,
  "release_replay_gain" real,
  "artist_display_name" text not null,
  "release_id" bigint,
  "media_library_id" bigint,
  "directory_id" bigint,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred
))");
            // Migrate data, with the new directory_id field set to null
            utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_backup 
SELECT
 id,
 version,
 scan_version,
 track_number,
 disc_number,
 total_track,
 disc_subtitle,
 name,
 duration,
 bitrate,
 bits_per_sample,
 channel_count,
 sample_rate,
 date,
 year,
 original_date,
 original_year,
 absolute_file_path,
 relative_file_path,
 file_size,
 file_last_write,
 file_added,
 has_cover,
 mbid,
 recording_mbid,
 copyright,
 copyright_url,
 track_replay_gain,
 release_replay_gain,
 artist_display_name,
 release_id,
 media_library_id,
 NULL
 FROM track)");
            utils::executeCommand(*session.getDboSession(), "DROP TABLE track");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_backup RENAME TO track");

            // Add a ref in image + rename path to absolute_file_path, need to recreate a new table
            utils::executeCommand(*session.getDboSession(), R"(
            CREATE TABLE IF NOT EXISTS "image_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_file_path" text not null,
  "stem" text not null,
  "file_last_write" text,
  "file_size" integer not null,
  "width" integer not null,
  "height" integer not null,
  "artist_id" bigint,
  "directory_id" bigint,
  constraint "fk_image_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_image_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred
))");

            // Migrate data, with the new directory_id field set to null
            utils::executeCommand(*session.getDboSession(), R"(INSERT INTO image_backup 
SELECT
 id,
 version,
 path,
 stem,
 file_last_write,
 file_size,
 width,
 height,
 artist_id,
 NULL
 FROM image
 )");
            utils::executeCommand(*session.getDboSession(), "DROP TABLE image");
            utils::executeCommand(*session.getDboSession(), "ALTER TABLE image_backup RENAME TO image");

            // Just increment the scan version of the settings to make the next scan rescan everything
            utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
        }

    } // namespace

    void migrateFromV61(Session& session)
    {
        // Added a media_library_id in Directory
        utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "directory_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_path" text not null,
  "name" text not null,
  "parent_directory_id" bigint,
  "media_library_id" bigint,
  constraint "fk_directory_parent_directory" foreign key ("parent_directory_id") references "directory" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_directory_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred
  ))");

        // Migrate data, with the new directory_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO directory_backup 
SELECT
 id,
 version,
 absolute_path,
 name,
 parent_directory_id,
 NULL
 FROM directory)");

        utils::executeCommand(*session.getDboSession(), "DROP TABLE directory");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE directory_backup RENAME TO directory");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV62(Session& session)
    {
        // Add a new column comment
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD comment TEXT NOT NULL DEFAULT ''");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV63(Session& session)
    {
        // Add a rated entities

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "rated_artist" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "rating" integer not null,
  "last_updated" text,
  "artist_id" bigint,
  "user_id" bigint,
  constraint "fk_rated_artist_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_rated_artist_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "rated_release" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "rating" integer not null,
  "last_updated" text,
  "release_id" bigint,
  "user_id" bigint,
  constraint "fk_rated_release_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_rated_release_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "rated_track" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "rating" bigint not null,
  "last_updated" text,
  "track_id" bigint,
  "user_id" bigint,
  constraint "fk_rated_track_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_rated_track_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
))");

        // Drop badly named index, will be recreated
        utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS listen_user_backend_date_time");
    }

    void migrateFromV64(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "label" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null
))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "release_label" (
  "label_id" bigint,
  "release_id" bigint,
  primary key ("label_id", "release_id"),
  constraint "fk_release_label_key1" foreign key ("label_id") references "label" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_release_label_key2" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "release_label_label" on "release_label" ("label_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "release_label_release" on "release_label" ("release_id"))");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV65(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD is_compilation BOOLEAN NOT NULL DEFAULT(false)");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV66(Session& session)
    {
        // New way of handling UI settings
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "ui_state" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "item" text not null,
  "value" text not null,
  "user_id" bigint,
  constraint "fk_ui_state_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user DROP COLUMN repeat_all");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user DROP COLUMN radio");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user DROP COLUMN cur_playing_track_pos");
    }

    void migrateFromV67(Session& session)
    {
        // Add a ref to release in image
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE "image_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_file_path" text not null,
  "stem" text not null,
  "file_last_write" text,
  "file_size" integer not null,
  "width" integer not null,
  "height" integer not null,
  "artist_id" bigint,
  "release_id" bigint,
  "directory_id" bigint,
  constraint "fk_image_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_image_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_image_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred
))");

        // Migrate data, with the new release_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO image_backup 
SELECT
 id,
 version,
 absolute_file_path,
 stem,
 file_last_write,
 file_size,
 width,
 height,
 artist_id,
 NULL,
 directory_id
 FROM image
 )");
        utils::executeCommand(*session.getDboSession(), "DROP TABLE image");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE image_backup RENAME TO image");

        // Changed some indexes for the image table -> remove all the previoulsy created index, the createIndexesIfNeeded will recreate them all
        std::vector<std::string> indexeNames{ utils::fetchQueryResults(session.getDboSession()->query<std::string>(R"(SELECT name FROM sqlite_master WHERE type = 'index' AND name LIKE '%_idx')")) };
        for (const auto& indexName : indexeNames)
            utils::executeCommand(*session.getDboSession(), "DROP INDEX " + indexName);

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV68(Session& session)
    {
        // Changed the way we ref images from release and artists (several releases and artist can now share the same image)
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE "release_backup" (
"id" integer primary key autoincrement,
"version" integer not null,
"name" text not null,
"sort_name" text not null,
"mbid" text not null,
"group_mbid" text not null,
"total_disc" integer,
"artist_display_name" text not null,
"is_compilation" boolean not null,
"image_id" bigint,
constraint "fk_release_image" foreign key ("image_id") references "image" ("id") on delete set null deferrable initially deferred))");

        // Migrate data, with the new image_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO release_backup 
SELECT
 id,
 version,
 name,
 sort_name,
 mbid,
 group_mbid,
 total_disc,
 COALESCE(artist_display_name, ""),
 is_compilation,
 NULL
 FROM release
 )");
        utils::executeCommand(*session.getDboSession(), "DROP TABLE release");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE release_backup RENAME TO release");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "artist_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "sort_name" text not null,
  "mbid" text not null,
  "image_id" bigint,
  constraint "fk_artist_image" foreign key ("image_id") references "image" ("id") on delete set null deferrable initially deferred
))");

        // Migrate data, with the new image_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO artist_backup 
SELECT
 id,
 version,
 name,
 sort_name,
 mbid,
 NULL
 FROM artist
 )");

        utils::executeCommand(*session.getDboSession(), "DROP TABLE artist");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE artist_backup RENAME TO artist");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV69(Session& session)
    {
        // Add a field in UI settings
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user ADD COLUMN ui_artist_release_sort_method NOT NULL DEFAULT 7"); // 7 = ReleaseSortMethod::OriginalDateDesc
    }

    void migrateFromV70(Session& session)
    {
        // Add a file name/stem in tracks
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD COLUMN file_stem TEXT NOT NULL DEFAULT ''");

        // New table TrackLyrics
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_lyrics" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_file_path" text not null,
  "stem" text not null,
  "file_last_write" text,
  "file_size" integer not null,
  "lines" text not null,
  "language" text not null,
  "offset" integer,
  "display_artist" text not null,
  "display_title" text not null,
  "synchronized" boolean not null,
  "track_id" bigint,
  "directory_id" bigint,
  constraint "fk_track_lyrics_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_lyrics_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred
))");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV71(Session& session)
    {
        // Add a file name/stem in tracks
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "playqueue" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "current_index" integer not null,
  "current_position_in_track" integer,
  "last_modified_date_time" text,
  "user_id" bigint,
  constraint "fk_playqueue_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "playqueue_track" (
  "playqueue_id" bigint,
  "track_id" bigint not null,
  primary key ("playqueue_id", "track_id"),
  constraint "fk_playqueue_track_key1" foreign key ("playqueue_id") references "playqueue" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_playqueue_track_key2" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "playqueue_track_playqueue" on "playqueue_track" ("playqueue_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "playqueue_track_track" on "playqueue_track" ("track_id"))");
    }

    void migrateFromV72(Session& session)
    {
        // Add catalog number
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD barcode TEXT NOT NULL DEFAULT ''");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV73(Session& session)
    {
        // Remove any trailing '/' in library paths
        utils::executeCommand(*session.getDboSession(), "UPDATE media_library SET path = rtrim(path, '/') WHERE path LIKE '%/'");
    }

    void migrateFromV74(Session& session)
    {
        // New auth token authentication for Subsonic API
        // Previous tokens are not usable any more, no problem since they are just used for the ui's "remember me" feature
        utils::executeCommand(*session.getDboSession(), "DELETE FROM auth_token");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE auth_token ADD domain TEXT NOT NULL");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE auth_token ADD use_count INTEGER NOT NULL");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE auth_token ADD last_used TEXT");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE auth_token ADD max_use_count INTEGER");

        utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS auth_token_user_idx");
        utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS auth_token_expiry_idx");
        utils::executeCommand(*session.getDboSession(), "DROP INDEX IF EXISTS auth_token_value_idx");
    }

    void migrateFromV75(Session& session)
    {
        // Added a new option to set the bcrypt count to be use to hash user's passwords
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user ADD bcrypt_round_count INTEGER NOT NULL DEFAULT(7)");
    }

    void migrateFromV76(Session& session)
    {
        // Rename public -> visibility (false is Private(0) and true is Public(1))
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE tracklist RENAME COLUMN public TO visibility");

        // Supported extensions are now runtime
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings DROP COLUMN audio_file_extensions");

        // Add PlayListFile
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "playlist_file" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_file_path" text not null,
  "file_stem" text not null,
  "file_size" bigint not null,
  "file_last_write" text,
  "name" text not null,
  "entries" text not null,
  "media_library_id" bigint,
  "directory_id" bigint,
  constraint "fk_playlist_file_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred,
  constraint "fk_playlist_file_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred
))");

        // Add a link into tracklist to ease cleanup
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "tracklist_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "type" integer not null,
  "visibility" integer not null,
  "creation_date_time" text,
  "last_modified_date_time" text,
  "user_id" bigint,
  "playlist_file_id" bigint,
  constraint "fk_tracklist_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_tracklist_playlist_file" foreign key ("playlist_file_id") references "playlist_file" ("id") on delete cascade deferrable initially deferred))");

        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO tracklist_backup
SELECT
  id,
  version,
  name,
  type,
  visibility,
  creation_date_time,
  last_modified_date_time,
  user_id,
  NULL AS playlist_file_id
FROM tracklist)");

        utils::executeCommand(*session.getDboSession(), R"(DROP TABLE tracklist)");
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE tracklist_backup RENAME TO tracklist)");

        // Add a file name in tracks
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD COLUMN file_name TEXT NOT NULL DEFAULT ''");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV77(Session& session)
    {
        // added new scan settings: skip single release playlists (default value is conservative, no need to rescan)
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN skip_single_release_playlists BOOLEAN NOT NULL DEFAULT(FALSE)");
    }

    void migrateFromV78(Session& session)
    {
        // added advisory tag support
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track ADD COLUMN advisory INTEGER NOT NULL DEFAULT(0)"); // 0 means unset

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV79(Session& session)
    {
        // Make sure we remove all the previoulsy created index, the createIndexesIfNeeded will recreate them all
        dropIndexes(session);

        // New partial date/time support
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track DROP COLUMN year");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track DROP COLUMN original_year");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV80(Session& session)
    {
        // Add release comment support
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE release ADD COLUMN comment TEXT NOT NULL DEFAULT ''");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV81(Session& session)
    {
        // Make sure we remove all the previoulsy created index, the createIndexesIfNeeded will recreate them all
        dropIndexes(session);

        // Add country + release country
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "country" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null
    ))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "release_country" (
        "country_id" bigint,
        "release_id" bigint,
        primary key ("country_id", "release_id"),
        constraint "fk_release_country_key1" foreign key ("country_id") references "country" ("id") on delete cascade deferrable initially deferred,
        constraint "fk_release_country_key2" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred
    ))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "release_country_country" on "release_country" ("country_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "release_country_release" on "release_country" ("release_id"))");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV82(Session& session)
    {
        // New setting to display inline artist relationships in the release view
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user ADD COLUMN ui_enable_inline_artist_relationships BOOLEAN NOT NULL DEFAULT(false)");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE user ADD COLUMN ui_inline_artist_relationships BIGINT NOT NULL DEFAULT(68)"); // Composer + Performer
    }

    void migrateFromV83(Session& session)
    {
        // New embedded track image handling
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track DROP COLUMN has_cover");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_embedded_image" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "hash" text not null,
  "size" integer not null,
  "width" integer not null,
  "height" integer not null,
  "mime_type" text not null
))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_embedded_image_link" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "index" integer not null,
  "is_preferred" boolean not null,
  "type" integer not null,
  "description" text not null,
  "track_id" bigint,
  "track_embedded_image_id" bigint,
  constraint "fk_track_embedded_image_link_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_embedded_image_link_track_embedded_image" foreign key ("track_embedded_image_id") references "track_embedded_image" ("id") on delete cascade deferrable initially deferred
    ))");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV84(Session& session)
    {
        // New artist info feature
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "artist_info" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "absolute_file_path" text not null,
  "file_last_write" text,
  "type" text not null,
  "gender" text not null,
  "disambiguation" text not null,
  "biography" text not null,
  "directory_id" bigint,
  "artist_id" bigint,
  constraint "fk_artist_info_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_artist_info_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred
    ))");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV85(Session& session)
    {
        dropIndexes(session);

        // Artist merging feature
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN allow_mbid_artist_merge BOOLEAN DEFAULT(false)");

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_artist_link ADD COLUMN artist_name TEXT NULL DEFAULT('')");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_artist_link ADD COLUMN artist_sort_name TEXT NULL DEFAULT('')");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_artist_link ADD COLUMN artist_mbid_matched BOOLEAN NOT NULL DEFAULT(false)");

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE artist_info ADD COLUMN name TEXT NULL DEFAULT('')");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE artist_info ADD COLUMN sort_name TEXT NULL DEFAULT('')");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE artist_info ADD COLUMN mbid_matched BOOLEAN NOT NULL DEFAULT(false)");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET scan_version = scan_version + 1");
    }

    void migrateFromV86(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN name TEXT NOT NULL DEFAULT('')");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings RENAME COLUMN scan_version TO audio_scan_version");
    }

    void migrateFromV87(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN artists_to_not_split TEXT NOT NULL DEFAULT('')");
    }

    void migrateFromV88(Session& session)
    {
        // Badly populated mbid_matched fields for tracks and artist info: need to rescan everything
        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV89(Session& session)
    {
        // ArtistInfo need to be force rescanned: introduced a field for this
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN artist_info_scan_version INTEGER NOT NULL DEFAULT(0)");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE artist_info ADD COLUMN scan_version INTEGER NOT NULL DEFAULT(0)");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET artist_info_scan_version = artist_info_scan_version + 1");
    }

    void migrateFromV90(Session& session)
    {
        // Added a fallback for missing name, using parent directory name
        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET artist_info_scan_version = artist_info_scan_version + 1");
    }

    void migrateFromV91(Session& session)
    {
        dropIndexes(session);
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_embedded_image_link DROP COLUMN is_preferred");
    }

    void migrateFromV92(Session& session)
    {
        // Create the new artwork table
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "artwork" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "track_embedded_image_id" bigint,
  "image_id" bigint,
  constraint "fk_artwork_track_embedded_image" foreign key ("track_embedded_image_id") references "track_embedded_image" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_artwork_image" foreign key ("image_id") references "image" ("id") on delete cascade deferrable initially deferred))");

        // Replaced image by artwork for release
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "release_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "sort_name" text not null,
  "mbid" text not null,
  "group_mbid" text not null,
  "total_disc" integer,
  "artist_display_name" text not null,
  "is_compilation" boolean not null,
  "barcode" text not null,
  "comment" text not null,
  "preferred_artwork_id" bigint,
  constraint "fk_release_preferred_artwork" foreign key ("preferred_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred))");
        // Migrate data, with the new preferred_artwork_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO release_backup
SELECT
 id,
 version,
 name,
 sort_name,
 mbid,
 group_mbid,
 total_disc,
 COALESCE(artist_display_name, ''),
 is_compilation,
 barcode,
 comment,
 NULL as preferred_artwork_id
FROM release)");

        utils::executeCommand(*session.getDboSession(), "DROP TABLE release");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE release_backup RENAME TO release");

        // Replaced image by artwork for track
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "track_number" integer,
  "disc_number" integer,
  "total_track" integer,
  "disc_subtitle" text not null,
  "name" text not null,
  "duration" integer,
  "bitrate" integer not null,
  "bits_per_sample" integer not null,
  "channel_count" integer not null,
  "sample_rate" integer not null,
  "date" text,
  "original_date" text,
  "absolute_file_path" text not null,
  "relative_file_path" text not null,
  "file_stem" text not null,
  "file_name" text not null,
  "file_size" bigint not null,
  "file_last_write" text,
  "file_added" text,
  "mbid" text not null,
  "recording_mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "advisory" integer not null,
  "track_replay_gain" real,
  "release_replay_gain" real,
  "artist_display_name" text not null,
  "comment" text not null,
  "release_id" bigint,
  "media_library_id" bigint,
  "directory_id" bigint,
  "preferred_artwork_id" bigint,
  "preferred_media_artwork_id" bigint,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_preferred_artwork" foreign key ("preferred_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_preferred_media_artwork" foreign key ("preferred_media_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred
    ))");
        // Migrate data, with the new preferred_artwork_id and preferred_media_artwork_id fields set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_backup
SELECT
 id,
 version,
 scan_version,
 track_number,
 disc_number,
 total_track,
 disc_subtitle,
 name,
 duration,
 bitrate,
 bits_per_sample,
 channel_count,
 sample_rate,
 date,
 original_date,
 absolute_file_path,
 relative_file_path,
 file_stem,
 file_name,
 file_size,
 file_last_write,
 file_added,
 mbid,
 recording_mbid,
 copyright,
 copyright_url,
 advisory,
 track_replay_gain,
 release_replay_gain,
 artist_display_name,
 comment,
 release_id,
 media_library_id,
 directory_id,
 NULL as preferred_artwork_id,
 NULL as preferred_media_artwork_id
FROM track)");
        utils::executeCommand(*session.getDboSession(), "DROP TABLE track");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_backup RENAME TO track");

        // Replaced image by artwork for artist
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "artist_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "sort_name" text not null,
  "mbid" text not null,
  "preferred_artwork_id" bigint,
  constraint "fk_artist_preferred_artwork" foreign key ("preferred_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred
    ))");
        // Migrate data, with the new preferred_artwork_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO artist_backup
SELECT
 id,
 version,
 name,
 sort_name,
 mbid,
 NULL as preferred_artwork_id
FROM artist)");

        utils::executeCommand(*session.getDboSession(), "DROP TABLE artist");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE artist_backup RENAME TO artist");

        // Just increment the scan version of the settings to make the next scan rescan everything
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV93(Session& session)
    {
        // add artist_image_fallback_to_release in ScanSettings
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN artist_image_fallback_to_release BOOLEAN NOT NULL DEFAULT(false)");
    }

    void migrateFromV94(Session& session)
    {
        // Removed not that useful columns in track
        dropIndexes(session);

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track DROP COLUMN relative_file_path");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track DROP COLUMN file_stem");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track DROP COLUMN file_name");
    }

    void migrateFromV95(Session& session)
    {
        // Make sure each image and each embessed image has an artwork object
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO artwork (version, track_embedded_image_id)
SELECT 1 AS version, tei.id
FROM track_embedded_image tei
LEFT JOIN artwork art ON tei.id = art.track_embedded_image_id
WHERE art.track_embedded_image_id IS NULL)");

        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO artwork (version, image_id)
SELECT 1 AS version, img.id
FROM image img
LEFT JOIN artwork art ON img.id = art.image_id
WHERE art.image_id IS NULL)");
    }

    void migrateFromV96(Session& session)
    {
        // Removed not that useful indexes
        dropIndexes(session);
    }

    void migrateFromV97(Session& session)
    {
        // Removed not that useful indexes
        dropIndexes(session);
    }

    void migrateFromV98(Session& session)
    {
        // Medium support
        dropIndexes(session);

        // New table for mediums
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "medium" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "position" integer,
  "track_count" integer,
  "media" text not null,
  "replay_gain" real,
  "release_id" bigint,
  "preferred_artwork_id" bigint,
  constraint "fk_medium_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_medium_preferred_artwork" foreign key ("preferred_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred
  ))");

        // New primary key in track -> need to recreate the table
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "track_number" integer,
  "name" text not null,
  "duration" integer,
  "bitrate" integer not null,
  "bits_per_sample" integer not null,
  "channel_count" integer not null,
  "sample_rate" integer not null,
  "date" text,
  "original_date" text,
  "absolute_file_path" text not null,
  "file_size" bigint not null,
  "file_last_write" text,
  "file_added" text,
  "mbid" text not null,
  "recording_mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "advisory" integer not null,
  "replay_gain" real,
  "artist_display_name" text not null,
  "comment" text not null,
  "medium_id" bigint,
  "release_id" bigint,
  "media_library_id" bigint,
  "directory_id" bigint,
  "preferred_artwork_id" bigint,
  "preferred_media_artwork_id" bigint,
  constraint "fk_track_medium" foreign key ("medium_id") references "medium" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_preferred_artwork" foreign key ("preferred_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_preferred_media_artwork" foreign key ("preferred_media_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred
    ))");

        // Migrate data:
        // - removed disc_number, total_track, disc_subtitle, release_replay_gain
        // - renamed track_replay_gain to replay_gain
        // - with the new medium_id field set to null
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_backup
SELECT
 id,
 version,
 scan_version,
 track_number,
 name,
 duration,
 bitrate,
 bits_per_sample,
 channel_count,
 sample_rate,
 date,
 original_date,
 absolute_file_path,
 file_size,
 file_last_write,
 file_added,
 mbid,
 recording_mbid,
 copyright,
 copyright_url,
 advisory,
 track_replay_gain AS replay_gain,
 artist_display_name,
 comment,
 NULL as medium_id,
 release_id,
 media_library_id,
 directory_id,
 preferred_artwork_id,
 preferred_media_artwork_id
FROM track)");

        utils::executeCommand(*session.getDboSession(), "DROP TABLE track");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_backup RENAME TO track");

        // Just increment the scan version of the settings to make the next scan rescan all audio files
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV99(Session& session)
    {
        // Podcast support

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE image ADD COLUMN mime_type TEXT NOT NULL DEFAULT ''");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "podcast" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "url" text not null,
  "delete_requested" boolean not null,
  "title" text not null,
  "link" text not null,
  "description" text not null,
  "language" text not null,
  "copyright" text not null,
  "last_build_date" text,
  "author" text not null,
  "category" text not null,
  "explicit" boolean not null,
  "image_url" text not null,
  "owner_email" text not null,
  "owner_name" text not null,
  "subtitle" text not null,
  "summary" text not null,
  "artwork_id" bigint,
  constraint "fk_podcast_artwork" foreign key ("artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred))");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "podcast_episode" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "manual_download_state" integer not null,
  "audio_relative_file_path" text not null,
  "title" text not null,
  "link" text not null,
  "description" text not null,
  "author" text not null,
  "category" text not null,
  "enclosure_url" text not null,
  "enclosure_content_type" text not null,
  "enclosure_size" integer not null,
  "pub_date" text,
  "image_url" text not null,
  "subtitle" text not null,
  "summary" text not null,
  "explicit" boolean not null,
  "duration" integer,
  "artwork_id" bigint,
  "podcast_id" bigint,
  constraint "fk_podcast_episode_artwork" foreign key ("artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred,
  constraint "fk_podcast_episode_podcast" foreign key ("podcast_id") references "podcast" ("id") on delete cascade deferrable initially deferred))");
    }

    void migrateFromV100(Session& session)
    {
        // Add container and codec to track table + made bits_per_sample optional

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_backup" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "scan_version" integer not null,
  "absolute_file_path" text not null,
  "file_size" bigint not null,
  "file_last_write" text,
  "file_added" text,
  "duration" integer,
  "container" integer not null,
  "codec" integer not null,
  "bitrate" integer not null,
  "channel_count" integer not null,
  "sample_rate" integer not null,
  "bits_per_sample" integer,
  "replay_gain" real,
  "track_number" integer,
  "name" text not null,
  "date" text,
  "original_date" text,
  "mbid" text not null,
  "recording_mbid" text not null,
  "copyright" text not null,
  "copyright_url" text not null,
  "artist_display_name" text not null,
  "comment" text not null,
  "advisory" integer not null,
  "medium_id" bigint,
  "release_id" bigint,
  "media_library_id" bigint,
  "directory_id" bigint,
  "preferred_artwork_id" bigint,
  "preferred_media_artwork_id" bigint,
  constraint "fk_track_medium" foreign key ("medium_id") references "medium" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_media_library" foreign key ("media_library_id") references "media_library" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_directory" foreign key ("directory_id") references "directory" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_preferred_artwork" foreign key ("preferred_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred,
  constraint "fk_track_preferred_media_artwork" foreign key ("preferred_media_artwork_id") references "artwork" ("id") on delete set null deferrable initially deferred))");

        // Copy data from track to track_backup
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_backup
  SELECT
    id,
    version,
    scan_version,
    absolute_file_path,
    file_size,
    file_last_write,
    file_added,
    duration,
    0 as container,
    0 as codec,
    bitrate,
    channel_count,
    sample_rate,
    CASE WHEN bits_per_sample = 0 THEN NULL ELSE bits_per_sample END as bits_per_sample,
    replay_gain,
    track_number,
    name,
    date,
    original_date,
    mbid,
    recording_mbid,
    copyright,
    copyright_url,
    artist_display_name,
    comment,
    advisory,
    medium_id,
    release_id,
    media_library_id,
    directory_id,
    preferred_artwork_id,
    preferred_media_artwork_id
    FROM track)");

        utils::executeCommand(*session.getDboSession(), "DROP TABLE track");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE track_backup RENAME TO track");

        // Just increment the scan version of the settings to make the next scan rescan all audio files
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV101(Session& session)
    {
        // Add audio properties for podcast episodes
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD container INTEGER NOT NULL DEFAULT(0)"); // 0 means unknown
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD codec INTEGER NOT NULL DEFAULT(0)");     // 0 means unknown
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD bitrate INTEGER NOT NULL DEFAULT(0)");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD channel_count INTEGER NOT NULL DEFAULT(0)");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD sample_rate INTEGER NOT NULL DEFAULT(0)");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD bits_per_sample INTEGER");
    }

    void migrateFromV102(Session& session)
    {
        // New link to artists from releases
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "release_artist_link" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "artist_name" text not null,
  "artist_sort_name" text not null,
  "artist_mbid_matched" boolean not null,
  "release_id" bigint,
  "artist_id" bigint,
  constraint "fk_release_artist_link_release" foreign key ("release_id") references "release" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_release_artist_link_artist" foreign key ("artist_id") references "artist" ("id") on delete cascade deferrable initially deferred
    ))");

        // Remove all artist links where the link type is TrackArtistLinkType::ReleaseArtist = 8
        utils::executeCommand(*session.getDboSession(), R"(DELETE FROM track_artist_link WHERE type = 8)");

        // Remove outdated UI state entries
        utils::executeCommand(*session.getDboSession(), R"(DELETE FROM ui_state WHERE item = 'artists_link_type')");

        // Just increment the scan version of the settings to make the next scan rescan all audio files
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV103(Session& session)
    {
        // Drop previous track_audio_features with a brand new table dedicated to embeddings
        utils::executeCommand(*session.getDboSession(), R"(DROP TABLE track_features)");

        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_musicnn_embeddings" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "data" blob not null,
  "track_id" bigint,
  constraint "fk_track_musicnn_embeddings_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred
    ))");

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings RENAME COLUMN similarity_engine_type TO recommendation_engine_type");
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE scan_settings ADD COLUMN musicnn_model_identifier TEXT NOT NULL DEFAULT ''");
    }

    void migrateFromV104(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE "playlist_file" ADD COLUMN "preferred_artwork_id" bigint)");
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE "playlist_file" ADD COLUMN "cover_image_file" text NOT NULL DEFAULT '')");
    }

    void migrateFromV105(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE "user" ADD COLUMN "lastfm_api_key" TEXT NOT NULL DEFAULT '')");
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE "user" ADD COLUMN "lastfm_api_secret" TEXT NOT NULL DEFAULT '')");
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE "user" ADD COLUMN "lastfm_session_key" TEXT NOT NULL DEFAULT '')");
    }

    void migrateFromV106(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS artist_name_mbid_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS artist_mbid_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS release_mbid_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS release_group_mbid_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS track_mbid_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS track_recording_mbid_idx");

        auto convertMBIDColumn = [&](std::string_view table, std::string_view column) {
            LMS_LOG(DB, INFO, "Migrating '" << column << "' from table '" << table << "'...");

            utils::executeCommand(dboSession, "ALTER TABLE " + std::string{ table } + " ADD COLUMN " + std::string{ column } + "_new BLOB");

            // Fetch all non-empty MBIDs and convert to blobs
            using Row = std::tuple<long long, std::string>;
            std::vector<std::pair<long long, std::vector<unsigned char>>> rows;
            const auto queryResults{ dboSession.query<Row>("SELECT id, " + std::string{ column } + " FROM " + std::string{ table } + " WHERE " + std::string{ column } + " != ''") };
            std::string hexStr;
            hexStr.reserve(32);
            utils::forEachQueryResult(queryResults, [&](const Row& row) {
                hexStr.clear();
                const auto& uuid{ std::get<1>(row) };
                for (char c : uuid)
                {
                    if (c != '-')
                        hexStr.push_back(c);
                }
                const auto blob{ core::stringUtils::stringFromHex(hexStr) };
                if (blob && blob->size() == 16)
                    rows.emplace_back(std::get<0>(row), std::vector<unsigned char>{ blob->begin(), blob->end() });
            });

            // Update with prepared statement loop
            Wt::Dbo::Transaction transaction{ dboSession };
            auto update{ transaction.connection()->prepareStatement("UPDATE " + std::string{ table } + " SET " + std::string{ column } + "_new = ? WHERE id = ?") };
            for (const auto& [id, blob] : rows)
            {
                update->bind(0, blob);
                update->bind(1, id);
                update->execute();
                update->reset();
            }

            utils::executeCommand(dboSession, "ALTER TABLE " + std::string{ table } + " DROP COLUMN " + std::string{ column });
            utils::executeCommand(dboSession, "ALTER TABLE " + std::string{ table } + " RENAME COLUMN " + std::string{ column } + "_new TO " + std::string{ column });
        };

        convertMBIDColumn("artist", "mbid");
        convertMBIDColumn("release", "mbid");
        convertMBIDColumn("release", "group_mbid");
        convertMBIDColumn("track", "mbid");
        convertMBIDColumn("track", "recording_mbid");
    }

    void migrateFromV107(Session& session)
    {
        // Extract Genre, Mood, Language and Grouping from Cluster (keep it for user tags)
        LMS_LOG(DB, INFO, "Migrating genre...");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "genre" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "track_count" integer not null default 0,
  "release_count" integer not null default 0
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_genre" (
  "track_id" bigint,
  "genre_id" bigint,
  primary key ("track_id", "genre_id"),
  constraint "fk_track_genre_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_genre_genre" foreign key ("genre_id") references "genre" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO genre (version, name, track_count, release_count)
SELECT 0, c.name, SUM(c.track_count), SUM(c.release_count) FROM cluster c
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
WHERE ct.name = 'GENRE'
GROUP BY c.name)");
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_genre (track_id, genre_id)
SELECT DISTINCT tc.track_id, g.id FROM track_cluster tc
INNER JOIN cluster c ON c.id = tc.cluster_id
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
INNER JOIN genre g ON g.name = c.name
WHERE ct.name = 'GENRE')");

        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_genre_genre" ON "track_genre" ("genre_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_genre_track" ON "track_genre" ("track_id"))");

        LMS_LOG(DB, INFO, "Migrating mood...");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "mood" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_mood" (
  "track_id" bigint,
  "mood_id" bigint,
  primary key ("track_id", "mood_id"),
  constraint "fk_track_mood_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_mood_mood" foreign key ("mood_id") references "mood" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO mood (version, name)
SELECT DISTINCT 0, c.name FROM cluster c
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
WHERE ct.name = 'MOOD')");
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_mood (track_id, mood_id)
SELECT DISTINCT tc.track_id, m.id FROM track_cluster tc
INNER JOIN cluster c ON c.id = tc.cluster_id
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
INNER JOIN mood m ON m.name = c.name
WHERE ct.name = 'MOOD')");

        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_mood_mood" ON "track_mood" ("mood_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_mood_track" ON "track_mood" ("track_id"))");

        LMS_LOG(DB, INFO, "Migrating language...");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "language" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_language" (
  "track_id" bigint,
  "language_id" bigint,
  primary key ("track_id", "language_id"),
  constraint "fk_track_language_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_language_language" foreign key ("language_id") references "language" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO language (version, name)
SELECT DISTINCT 0, c.name FROM cluster c
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
WHERE ct.name = 'LANGUAGE')");
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_language (track_id, language_id)
SELECT DISTINCT tc.track_id, l.id FROM track_cluster tc
INNER JOIN cluster c ON c.id = tc.cluster_id
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
INNER JOIN language l ON l.name = c.name
WHERE ct.name = 'LANGUAGE')");

        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_language_language" ON "track_language" ("language_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_language_track" ON "track_language" ("track_id"))");

        LMS_LOG(DB, INFO, "Migrating grouping...");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "grouping" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE TABLE IF NOT EXISTS "track_grouping" (
  "track_id" bigint,
  "grouping_id" bigint,
  primary key ("track_id", "grouping_id"),
  constraint "fk_track_grouping_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_grouping_grouping" foreign key ("grouping_id") references "grouping" ("id") on delete cascade deferrable initially deferred
))");

        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO grouping (version, name)
SELECT DISTINCT 0, c.name FROM cluster c
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
WHERE ct.name = 'GROUPING')");
        utils::executeCommand(*session.getDboSession(), R"(INSERT INTO track_grouping (track_id, grouping_id)
SELECT DISTINCT tc.track_id, g.id FROM track_cluster tc
INNER JOIN cluster c ON c.id = tc.cluster_id
INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id
INNER JOIN grouping g ON g.name = c.name
WHERE ct.name = 'GROUPING')");

        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_grouping_grouping" ON "track_grouping" ("grouping_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_grouping_track" ON "track_grouping" ("track_id"))");

        utils::executeCommand(*session.getDboSession(), R"(DELETE FROM track_cluster WHERE cluster_id IN (SELECT c.id FROM cluster c INNER JOIN cluster_type ct ON ct.id = c.cluster_type_id WHERE ct.name IN ('GENRE', 'MOOD', 'LANGUAGE', 'GROUPING')))");
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE cluster DROP COLUMN track_count)");
        utils::executeCommand(*session.getDboSession(), R"(ALTER TABLE cluster DROP COLUMN release_count)");
        utils::executeCommand(*session.getDboSession(), R"(DELETE FROM cluster WHERE cluster_type_id IN (SELECT id FROM cluster_type WHERE name IN ('GENRE', 'MOOD', 'LANGUAGE', 'GROUPING')))");
        utils::executeCommand(*session.getDboSession(), R"(DELETE FROM cluster_type WHERE name IN ('GENRE', 'MOOD', 'LANGUAGE', 'GROUPING'))");
    }

    void migrateFromV108(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "work" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "mbid" blob
))");
        utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "track_work" (
  "work_id" bigint,
  "track_id" bigint,
  primary key ("work_id", "track_id"),
  constraint "fk_track_work_key1" foreign key ("work_id") references "work" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_track_work_key2" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred
))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_work_work" on "track_work" ("work_id"))");
        utils::executeCommand(*session.getDboSession(), R"(CREATE INDEX "track_work_track" on "track_work" ("track_id"))");
        utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "track_movement" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "name" text not null,
  "number" integer,
  "count" integer,
  "track_id" bigint,
  constraint "fk_track_movement_track" foreign key ("track_id") references "track" ("id") on delete cascade deferrable initially deferred
))");

        // Just increment the scan version of the settings to make the next scan rescan all audio files
        utils::executeCommand(*session.getDboSession(), "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV109(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), R"(
CREATE TABLE IF NOT EXISTS "server_info" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "instance_id" blob not null
))");
    }

    void migrateFromV110(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        LMS_LOG(DB, INFO, "Splitting listen delivery state into a dedicated table...");

        // Make sure we remove all the previously created index, the createIndexesIfNeeded will recreate them all
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS listen_backend_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS listen_user_backend_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS listen_user_backend_date_time_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS listen_track_user_backend_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS listen_user_track_backend_date_time_idx");

        // Create the replacement index now to not run unindexed now that the old indexes are gone
        utils::executeCommand(dboSession, R"(CREATE INDEX IF NOT EXISTS listen_user_track_date_time_idx ON listen(user_id,track_id,date_time))");

        utils::executeCommand(dboSession, R"(
CREATE TABLE IF NOT EXISTS "listen_backend_sync" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "backend" integer not null,
  "sync_state" integer not null,
  "listen_id" bigint,
  constraint "fk_listen_backend_sync_listen" foreign key ("listen_id") references "listen" ("id") on delete cascade deferrable initially deferred
))");

        const int listenCountBefore{ utils::fetchQuerySingleResult(dboSession.query<int>("SELECT COUNT(*) FROM listen")) };

        // Collapse rows that used to represent the same playback event once per backend into a single canonical row,
        // recording one listen_backend_sync entry per non-Internal backend that had a row in the group.
        // sync_state priority when a group has more than one row for the same backend (shouldn't normally happen): Synchronized > PendingAdd > PendingRemove
        utils::executeCommand(dboSession, R"(
INSERT INTO listen_backend_sync (version, listen_id, backend, sync_state)
SELECT 0, c.canonical_id, l.backend,
       CASE MIN(CASE l.sync_state WHEN 1 THEN 0 WHEN 0 THEN 1 ELSE 2 END)
            WHEN 0 THEN 1
            WHEN 1 THEN 0
            ELSE 2
       END
FROM listen l
JOIN (
  SELECT user_id, track_id, date_time, MIN(id) AS canonical_id
  FROM listen
  GROUP BY user_id, track_id, date_time
) c ON c.user_id = l.user_id AND c.track_id = l.track_id AND c.date_time = l.date_time
WHERE l.backend != 0
GROUP BY c.canonical_id, l.backend)");

        utils::executeCommand(dboSession, R"(
DELETE FROM listen WHERE id NOT IN (
  SELECT MIN(id) FROM listen GROUP BY user_id, track_id, date_time
))");

        const int listenCountAfter{ utils::fetchQuerySingleResult(dboSession.query<int>("SELECT COUNT(*) FROM listen")) };
        const int deliveryCount{ utils::fetchQuerySingleResult(dboSession.query<int>("SELECT COUNT(*) FROM listen_backend_sync")) };
        LMS_LOG(DB, INFO, "Collapsed " << listenCountBefore << " listen rows into " << listenCountAfter << ", created " << deliveryCount << " listen_backend_sync rows");

        utils::executeCommand(dboSession, R"(ALTER TABLE "listen" DROP COLUMN "backend")");
        utils::executeCommand(dboSession, R"(ALTER TABLE "listen" DROP COLUMN "sync_state")");

        // A user can now enable zero, one or more scrobbling backends at once (bitmask). "Internal" is no longer a togglable backend:
        // recording a Listen row is itself the "Internal" behavior, so a user whose old single backend was Internal ends up with an empty set.
        utils::executeCommand(dboSession, R"(ALTER TABLE "user" ADD COLUMN "scrobbling_backends" bigint not null default 0)");
        utils::executeCommand(dboSession, R"(UPDATE "user" SET "scrobbling_backends" = (1 << "scrobbling_backend") WHERE "scrobbling_backend" != 0)");
        utils::executeCommand(dboSession, R"(ALTER TABLE "user" DROP COLUMN "scrobbling_backend")");
    }

    void migrateFromV111(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        LMS_LOG(DB, INFO, "Extracting feedback delivery state into dedicated tables...");

        struct StarredTableInfo
        {
            std::string_view oldTable;
            std::string_view newTable;
            std::string_view sourceIdColumn;
        };

        constexpr std::array starredTables{
            StarredTableInfo{ .oldTable = "starred_track", .newTable = "track_feedback", .sourceIdColumn = "track_id" },
            StarredTableInfo{ .oldTable = "starred_artist", .newTable = "artist_feedback", .sourceIdColumn = "artist_id" },
            StarredTableInfo{ .oldTable = "starred_release", .newTable = "release_feedback", .sourceIdColumn = "release_id" },
        };

        for (const StarredTableInfo& info : starredTables)
        {
            const std::string oldTable{ info.oldTable };
            const std::string newTable{ info.newTable };
            const std::string sourceIdColumn{ info.sourceIdColumn };
            const std::string backendSyncTable{ newTable + "_backend_sync" };
            const std::string syncFkColumn{ newTable + "_id" };

            utils::executeCommand(dboSession, "DROP INDEX IF EXISTS " + oldTable + "_user_backend_idx");
            utils::executeCommand(dboSession, "DROP INDEX IF EXISTS " + oldTable + "_" + sourceIdColumn.substr(0, sourceIdColumn.find('_')) + "_user_backend_idx");

            // Rename first: everything below operates on the final table name directly
            utils::executeCommand(dboSession, "ALTER TABLE " + oldTable + " RENAME TO " + newTable);

            utils::executeCommand(dboSession, R"(
CREATE TABLE IF NOT EXISTS ")" + backendSyncTable + R"(" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "backend" integer not null,
  "sync_state" integer not null,
  ")" + syncFkColumn + R"(" bigint,
  constraint "fk_)" + backendSyncTable + "_" + newTable
                                                  + R"(" foreign key (")" + syncFkColumn + R"(") references ")" + newTable + R"(" ("id") on delete cascade deferrable initially deferred
))");

            const int rowCountBefore{ utils::fetchQuerySingleResult(dboSession.query<int>("SELECT COUNT(*) FROM " + newTable)) };

            // Collapse rows that used to represent the same star once per backend into a single canonical row,
            // recording one *_backend_sync entry per non-Internal backend that had a row in the group
            // sync_state priority when a group has more than one row for the same backend (shouldn't normally happen): Synchronized > PendingAdd > PendingRemove
            utils::executeCommand(dboSession, R"(
INSERT INTO )" + backendSyncTable + R"( (version, )"
                                                  + syncFkColumn + R"(, backend, sync_state)
SELECT 0, c.canonical_id, s.backend,
       CASE MIN(CASE s.sync_state WHEN 1 THEN 0 WHEN 0 THEN 1 ELSE 2 END)
            WHEN 0 THEN 1
            WHEN 1 THEN 0
            ELSE 2
       END
FROM )" + newTable + R"( s
JOIN (
  SELECT user_id, )" + sourceIdColumn + R"(, MIN(id) AS canonical_id
  FROM )" + newTable + R"(
  GROUP BY user_id, )" + sourceIdColumn + R"(
) c ON c.user_id = s.user_id AND c.)" + sourceIdColumn
                                                  + R"( = s.)" + sourceIdColumn + R"(
WHERE s.backend != 0
GROUP BY c.canonical_id, s.backend)");

            // PendingRemove no longer exists as a distinct concept going forward (removal is just value=None, sent through the same path as any other value)
            // -> collapse it into PendingAdd so these rows still get resynced
            utils::executeCommand(dboSession, "UPDATE " + backendSyncTable + " SET sync_state = 0 WHERE sync_state = 2");
            utils::executeCommand(dboSession, R"(DELETE FROM )" + newTable + R"( WHERE id NOT IN (SELECT MIN(id) FROM )" + newTable + R"( GROUP BY user_id, )" + sourceIdColumn + R"())");

            const int rowCountAfter{ utils::fetchQuerySingleResult(dboSession.query<int>("SELECT COUNT(*) FROM " + newTable)) };
            const int deliveryCount{ utils::fetchQuerySingleResult(dboSession.query<int>("SELECT COUNT(*) FROM " + backendSyncTable)) };
            LMS_LOG(DB, INFO, "Collapsed " << rowCountBefore << " " << oldTable << " rows into " << rowCountAfter << " " << newTable << " rows, created " << deliveryCount << " " << backendSyncTable << " rows");

            utils::executeCommand(dboSession, R"(ALTER TABLE ")" + newTable + R"(" DROP COLUMN "backend")");
            utils::executeCommand(dboSession, R"(ALTER TABLE ")" + newTable + R"(" DROP COLUMN "sync_state")");
            // No "hated" or "pending removal" concept existed before this migration: every remaining row is a loved star (value 1).
            utils::executeCommand(dboSession, R"(ALTER TABLE ")" + newTable + R"(" ADD COLUMN "value" integer not null default 1)");
        }

        // A user can now enable zero, one or more feedback backends at once (bitmask). "Internal" is no longer a togglable backend:
        // recording a *_feedback row is itself the "Internal" behavior, so a user whose old single backend was Internal ends up with an empty set
        utils::executeCommand(dboSession, R"(ALTER TABLE "user" ADD COLUMN "feedback_backends" bigint not null default 0)");
        utils::executeCommand(dboSession, R"(UPDATE "user" SET "feedback_backends" = (1 << "feedback_backend") WHERE "feedback_backend" != 0)");
        utils::executeCommand(dboSession, R"(ALTER TABLE "user" DROP COLUMN "feedback_backend")");
    }

    void migrateFromV112(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // Index set rework
        dropIndexes(session);

        // Sort names are no longer synthesized from the name: clear them and let the next scan write back only what the tags actually carry
        utils::executeCommand(dboSession, "UPDATE artist SET sort_name = ''");
        utils::executeCommand(dboSession, "UPDATE release SET sort_name = ''");

        // Just increment the scan versions to make the next scan rescan everything
        utils::executeCommand(dboSession, "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
        utils::executeCommand(dboSession, "UPDATE scan_settings SET artist_info_scan_version = artist_info_scan_version + 1");
    }

    void migrateFromV113(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // Index definitions changed but not their names: createIndexesIfNeeded uses IF NOT EXISTS and would not rebuild them
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS label_name_idx");
        utils::executeCommand(dboSession, "DROP INDEX IF EXISTS release_type_name_idx");
    }

    void migrateFromV114(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // passthrough image support (webp, gif) -> replace mimetype by our own format, need to rescan everything
        utils::executeCommand(dboSession, "UPDATE track SET preferred_artwork_id = NULL, preferred_media_artwork_id = NULL");
        utils::executeCommand(dboSession, "UPDATE release SET preferred_artwork_id = NULL");
        utils::executeCommand(dboSession, "UPDATE artist SET preferred_artwork_id = NULL");
        utils::executeCommand(dboSession, "UPDATE medium SET preferred_artwork_id = NULL");
        utils::executeCommand(dboSession, "UPDATE playlist_file SET preferred_artwork_id = NULL");
        utils::executeCommand(dboSession, "UPDATE podcast SET artwork_id = NULL");
        utils::executeCommand(dboSession, "UPDATE podcast_episode SET artwork_id = NULL");

        utils::executeCommand(dboSession, "DELETE FROM track_embedded_image_link");
        utils::executeCommand(dboSession, "DELETE FROM artwork");
        utils::executeCommand(dboSession, "DELETE FROM image");
        utils::executeCommand(dboSession, "DELETE FROM track_embedded_image");
        utils::executeCommand(dboSession, "ALTER TABLE image ADD COLUMN format INTEGER NOT NULL");
        utils::executeCommand(dboSession, "ALTER TABLE image DROP COLUMN mime_type");
        utils::executeCommand(dboSession, "ALTER TABLE track_embedded_image ADD COLUMN format INTEGER NOT NULL");
        utils::executeCommand(dboSession, "ALTER TABLE track_embedded_image DROP COLUMN mime_type");

        // Just increment the scan versions to make the next scan rescan everything
        // Podcasts will download the missing images automatically
        utils::executeCommand(dboSession, "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV115(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // migrateFromV112 forgot release_artist_link.artist_sort_name (the link's own cached copy)
        utils::executeCommand(dboSession, "UPDATE release_artist_link SET artist_sort_name = ''");

        // Just increment the scan versions to make the next scan rescan everything
        utils::executeCommand(dboSession, "UPDATE scan_settings SET audio_scan_version = audio_scan_version + 1");
    }

    void migrateFromV116(Session& session)
    {
        // The UI filters are now stored in the browser
        utils::executeCommand(*session.getDboSession(), R"(DELETE FROM ui_state WHERE item IN ('filters_media_library_id', 'filters_label_id', 'filters_release_type_id', 'filters_codec', 'filters_genre_id', 'filters_grouping_id', 'filters_language_id', 'filters_mood_id'))");
    }

    void migrateFromV117(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // Play queues now hold their tracks in an internal track list (playqueue_track allowed no duplicates and kept no order)
        // Existing play queues (UI and Subsonic) are just dropped, along with every internal track list
        // Foreign keys are off during migrations: delete the entries explicitly
        utils::executeCommand(dboSession, "DELETE FROM tracklist_entry WHERE tracklist_id IN (SELECT id FROM tracklist WHERE type = 1)");
        utils::executeCommand(dboSession, "DELETE FROM tracklist WHERE type = 1");
        utils::executeCommand(dboSession, "DELETE FROM ui_state WHERE item = 'player_cur_playing_track_pos'");

        utils::executeCommand(dboSession, "DROP TABLE playqueue_track");
        utils::executeCommand(dboSession, "DROP TABLE playqueue");
        utils::executeCommand(dboSession, R"(CREATE TABLE "playqueue" (
  "id" integer primary key autoincrement,
  "version" integer not null,
  "type" integer not null,
  "current_index" integer not null,
  "current_position_in_track" integer,
  "last_modified_date_time" text,
  "user_id" bigint,
  "tracklist_id" bigint,
  constraint "fk_playqueue_user" foreign key ("user_id") references "user" ("id") on delete cascade deferrable initially deferred,
  constraint "fk_playqueue_tracklist" foreign key ("tracklist_id") references "tracklist" ("id") on delete cascade deferrable initially deferred
))");
    }

    void migrateFromV118(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // Search and sort now use folded copies of the names
        struct FoldedColumnInfo
        {
            std::string_view table;
            std::string_view column;
        };

        constexpr std::array foldedColumns{
            FoldedColumnInfo{ .table = "artist", .column = "name" },
            FoldedColumnInfo{ .table = "artist", .column = "sort_name" },
            FoldedColumnInfo{ .table = "release", .column = "name" },
            FoldedColumnInfo{ .table = "release", .column = "sort_name" },
            FoldedColumnInfo{ .table = "release", .column = "artist_display_name" },
            FoldedColumnInfo{ .table = "medium", .column = "name" },
            FoldedColumnInfo{ .table = "track", .column = "name" },
            FoldedColumnInfo{ .table = "tracklist", .column = "name" },
            FoldedColumnInfo{ .table = "directory", .column = "name" },
            FoldedColumnInfo{ .table = "genre", .column = "name" },
            FoldedColumnInfo{ .table = "grouping", .column = "name" },
            FoldedColumnInfo{ .table = "language", .column = "name" },
            FoldedColumnInfo{ .table = "mood", .column = "name" },
            FoldedColumnInfo{ .table = "cluster", .column = "name" },
            FoldedColumnInfo{ .table = "label", .column = "name" },
            FoldedColumnInfo{ .table = "release_type", .column = "name" },
        };

        for (const FoldedColumnInfo& info : foldedColumns)
        {
            const std::string table{ info.table };
            const std::string column{ info.column };
            const std::string foldedColumn{ "folded_" + column };

            LMS_LOG(DB, INFO, "Folding '" << column << "' from table '" << table << "'...");

            utils::executeCommand(dboSession, R"(ALTER TABLE ")" + table + R"(" ADD COLUMN ")" + foldedColumn + R"(" text not null default '')");

            // Each batch is fully read before being written back, and kept small to bound memory on large tables
            const std::string updateSql{ R"(UPDATE ")" + table + R"(" SET ")" + foldedColumn + R"(" = ? WHERE id = ?)" };
            using Row = std::tuple<IdType::ValueType, std::string>;
            constexpr int batchSize{ 1000 };
            IdType::ValueType lastId{};
            while (true)
            {
                const std::vector<Row> rows{ utils::fetchQueryResults(dboSession.query<Row>(R"(SELECT id, ")" + column + R"(" FROM ")" + table + R"(")").where("id > ?").bind(lastId).orderBy("id").limit(batchSize)) };
                for (const auto& [id, value] : rows)
                {
                    const std::string foldedValue{ core::stringUtils::foldForComparison(value) };
                    if (!foldedValue.empty())
                        utils::executeCommand(dboSession, updateSql, foldedValue, id);
                }

                if (rows.size() < static_cast<std::size_t>(batchSize))
                    break;

                lastId = std::get<0>(rows.back());
            }
        }

        // Search and sort indexes now use the folded columns
        dropIndexes(session);
    }

    void migrateFromV119(Session& session)
    {
        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD file_size BIGINT NOT NULL DEFAULT(0)");

        // Already downloaded episodes have no file size (some not even a container/codec) -> remove them all
        // The podcast service will remove all orphan files and download the episodes again on its next refresh
        utils::executeCommand(*session.getDboSession(), "UPDATE podcast_episode SET audio_relative_file_path = ''");

        utils::executeCommand(*session.getDboSession(), "ALTER TABLE podcast_episode ADD COLUMN download_failed BOOLEAN NOT NULL DEFAULT(false)");

        // Tracks with a duplicated work title got several mbid-less works with the same name, making the next lookup of that work crash (#905)
        // Remove these works and rescan their tracks (-1 never matches a real scan version)
        const std::string duplicatedWorkIds{ R"(
SELECT t_w1.work_id FROM track_work t_w1
JOIN work w1 ON w1.id = t_w1.work_id
JOIN track_work t_w2 ON t_w2.track_id = t_w1.track_id AND t_w2.work_id <> t_w1.work_id
JOIN work w2 ON w2.id = t_w2.work_id
WHERE w1.mbid IS NULL AND w2.mbid IS NULL AND w1.name = w2.name)" };
        utils::executeCommand(*session.getDboSession(), "UPDATE track SET scan_version = -1 WHERE id IN (SELECT track_id FROM track_work WHERE work_id IN (" + duplicatedWorkIds + "))");
        utils::executeCommand(*session.getDboSession(), "DELETE FROM work WHERE id IN (" + duplicatedWorkIds + ")");
        // Foreign keys are disabled during migrations: no cascade
        utils::executeCommand(*session.getDboSession(), "DELETE FROM track_work WHERE work_id NOT IN (SELECT id FROM work)");
    }

    void migrateFromV120(Session& session)
    {
        // Embedded pictures of FLAC files with an ID3v2 tag were ignored
        // container 5 = FLAC, -1 never matches a real scan version
        utils::executeCommand(*session.getDboSession(), "UPDATE track SET scan_version = -1 WHERE container = 5");
    }

    void migrateFromV121(Session& session)
    {
        auto& dboSession{ *session.getDboSession() };

        // These objects are now identified by their folded name: merge the ones that only differ by case, accents, etc. into the oldest one
        struct MergeInfo
        {
            std::string_view table;
            std::string_view uniqueColumns;
            std::string_view linkTable;
            std::string_view linkColumn;
        };

        constexpr std::array mergeInfos{
            MergeInfo{ .table = "cluster", .uniqueColumns = "cluster_type_id, folded_name", .linkTable = "track_cluster", .linkColumn = "cluster_id" },
            MergeInfo{ .table = "genre", .uniqueColumns = "folded_name", .linkTable = "track_genre", .linkColumn = "genre_id" },
            MergeInfo{ .table = "grouping", .uniqueColumns = "folded_name", .linkTable = "track_grouping", .linkColumn = "grouping_id" },
            MergeInfo{ .table = "label", .uniqueColumns = "folded_name", .linkTable = "release_label", .linkColumn = "label_id" },
            MergeInfo{ .table = "language", .uniqueColumns = "folded_name", .linkTable = "track_language", .linkColumn = "language_id" },
            MergeInfo{ .table = "mood", .uniqueColumns = "folded_name", .linkTable = "track_mood", .linkColumn = "mood_id" },
            MergeInfo{ .table = "release_type", .uniqueColumns = "folded_name", .linkTable = "release_release_type", .linkColumn = "release_type_id" },
        };

        for (const MergeInfo& info : mergeInfos)
        {
            const std::string table{ info.table };
            const std::string linkTable{ info.linkTable };
            const std::string linkColumn{ info.linkColumn };

            using DuplicateAndKeptIds = std::tuple<IdType::ValueType, IdType::ValueType>;
            const std::vector<DuplicateAndKeptIds> duplicates{ utils::fetchQueryResults(dboSession.query<DuplicateAndKeptIds>("SELECT d.id, d.kept_id FROM (SELECT id, MIN(id) OVER (PARTITION BY " + std::string{ info.uniqueColumns } + ") AS kept_id FROM " + table + ") d").where("d.id <> d.kept_id")) };

            LMS_LOG(DB, INFO, "Merging " << duplicates.size() << " duplicate(s) from table '" << table << "'...");

            for (const auto& [duplicateId, keptId] : duplicates)
            {
                // Links that cannot be moved are the ones that already exist on the kept object
                utils::executeCommand(dboSession, "UPDATE OR IGNORE " + linkTable + " SET " + linkColumn + " = ? WHERE " + linkColumn + " = ?", keptId, duplicateId);
                // Foreign keys are disabled during migrations: no cascade
                utils::executeCommand(dboSession, "DELETE FROM " + linkTable + " WHERE " + linkColumn + " = ?", duplicateId);
                utils::executeCommand(dboSession, "DELETE FROM " + table + " WHERE id = ?", duplicateId);
            }
        }

        // Only computed by the scanner when some files have changed
        utils::executeCommand(dboSession, R"(UPDATE genre SET
track_count = (SELECT COUNT(t.id) FROM track t INNER JOIN track_genre t_g ON t_g.track_id = t.id WHERE t_g.genre_id = genre.id),
release_count = (SELECT COUNT(DISTINCT t.release_id) FROM track t INNER JOIN track_genre t_g ON t_g.track_id = t.id WHERE t_g.genre_id = genre.id))");

        // Artists can now be matched by folded name: not enabled on existing installs
        utils::executeCommand(dboSession, "ALTER TABLE scan_settings ADD COLUMN allow_folded_artist_name_merge BOOLEAN NOT NULL DEFAULT(false)");

        auto addFoldedColumn{ [&](const std::string& table, const std::string& column) {
            const std::string foldedColumn{ "folded_" + column };

            LMS_LOG(DB, INFO, "Folding '" << column << "' from table '" << table << "'...");

            utils::executeCommand(dboSession, R"(ALTER TABLE ")" + table + R"(" ADD COLUMN ")" + foldedColumn + R"(" text not null default '')");

            // Each batch is fully read before being written back, and kept small to bound memory on large tables
            const std::string updateSql{ R"(UPDATE ")" + table + R"(" SET ")" + foldedColumn + R"(" = ? WHERE id = ?)" };
            using IdAndName = std::tuple<IdType::ValueType, std::string>;
            constexpr int batchSize{ 1000 };
            IdType::ValueType lastId{};
            while (true)
            {
                const std::vector<IdAndName> rows{ utils::fetchQueryResults(dboSession.query<IdAndName>(R"(SELECT id, ")" + column + R"(" FROM ")" + table + R"(")").where("id > ?").bind(lastId).orderBy("id").limit(batchSize)) };
                for (const auto& [id, name] : rows)
                {
                    const std::string foldedName{ core::stringUtils::foldForComparison(name) };
                    if (!foldedName.empty())
                        utils::executeCommand(dboSession, updateSql, foldedName, id);
                }

                if (rows.size() < static_cast<std::size_t>(batchSize))
                    break;

                lastId = std::get<0>(rows.back());
            }
        } };

        addFoldedColumn("track_artist_link", "artist_name");
        addFoldedColumn("release_artist_link", "artist_name");
        addFoldedColumn("artist_info", "name");

        // MusicNN input now matches better the one used in training: embeddings computed by the previous versions must be recomputed
        utils::executeCommand(dboSession, "UPDATE scan_settings SET musicnn_model_identifier = ''");

        // Folded name indexes are now unique and replace the name indexes
        dropIndexes(session);
    }

    void migrateFromV122(Session& session)
    {
        Wt::Dbo::Session& dboSession{ *session.getDboSession() };

        // Audio analysis can now set the genres of the tracks that have none: disabled by default
        utils::executeCommand(dboSession, "ALTER TABLE track ADD COLUMN genre_source INTEGER NOT NULL DEFAULT(0)");
        utils::executeCommand(dboSession, "UPDATE track SET genre_source = 1 WHERE id IN (SELECT track_id FROM track_genre)"); // all the existing genres come from the file tags
        utils::executeCommand(dboSession, "ALTER TABLE scan_settings ADD COLUMN audio_analysis_genre_mode INTEGER NOT NULL DEFAULT(0)");
    }

    std::optional<Version> doDbMigrationStep(Session& session)
    {
        constexpr std::string_view outdatedMsg{ "Outdated database, please rebuild it (delete the .db file and restart)" };

        ScopedNoForeignKeys noPragmaKeys{ session.getDb() };

        using MigrationFunction = std::function<void(Session&)>;

        static const std::map<unsigned, MigrationFunction> migrationFunctions{
            { 33, migrateFromV33 },
            { 34, migrateFromV34 },
            { 35, migrateFromV35 },
            { 36, migrateFromV36 },
            { 37, migrateFromV37 },
            { 38, migrateFromV38 },
            { 39, migrateFromV39 },
            { 40, migrateFromV40 },
            { 41, migrateFromV41 },
            { 42, migrateFromV42 },
            { 43, migrateFromV43 },
            { 44, migrateFromV44 },
            { 45, migrateFromV45 },
            { 46, migrateFromV46 },
            { 47, migrateFromV47 },
            { 48, migrateFromV48 },
            { 49, migrateFromV49 },
            { 50, migrateFromV50 },
            { 51, migrateFromV51 },
            { 52, migrateFromV52 },
            { 53, migrateFromV53 },
            { 54, migrateFromV54 },
            { 55, migrateFromV55 },
            { 56, migrateFromV56 },
            { 57, migrateFromV57 },
            { 58, migrateFromV58 },
            { 59, migrateFromV59 },
            { 60, migrateFromV60 },
            { 61, migrateFromV61 },
            { 62, migrateFromV62 },
            { 63, migrateFromV63 },
            { 64, migrateFromV64 },
            { 65, migrateFromV65 },
            { 66, migrateFromV66 },
            { 67, migrateFromV67 },
            { 68, migrateFromV68 },
            { 69, migrateFromV69 },
            { 70, migrateFromV70 },
            { 71, migrateFromV71 },
            { 72, migrateFromV72 },
            { 73, migrateFromV73 },
            { 74, migrateFromV74 },
            { 75, migrateFromV75 },
            { 76, migrateFromV76 },
            { 77, migrateFromV77 },
            { 78, migrateFromV78 },
            { 79, migrateFromV79 },
            { 80, migrateFromV80 },
            { 81, migrateFromV81 },
            { 82, migrateFromV82 },
            { 83, migrateFromV83 },
            { 84, migrateFromV84 },
            { 85, migrateFromV85 },
            { 86, migrateFromV86 },
            { 87, migrateFromV87 },
            { 88, migrateFromV88 },
            { 89, migrateFromV89 },
            { 90, migrateFromV90 },
            { 91, migrateFromV91 },
            { 92, migrateFromV92 },
            { 93, migrateFromV93 },
            { 94, migrateFromV94 },
            { 95, migrateFromV95 },
            { 96, migrateFromV96 },
            { 97, migrateFromV97 },
            { 98, migrateFromV98 },
            { 99, migrateFromV99 },
            { 100, migrateFromV100 },
            { 101, migrateFromV101 },
            { 102, migrateFromV102 },
            { 103, migrateFromV103 },
            { 104, migrateFromV104 },
            { 105, migrateFromV105 },
            { 106, migrateFromV106 },
            { 107, migrateFromV107 },
            { 108, migrateFromV108 },
            { 109, migrateFromV109 },
            { 110, migrateFromV110 },
            { 111, migrateFromV111 },
            { 112, migrateFromV112 },
            { 113, migrateFromV113 },
            { 114, migrateFromV114 },
            { 115, migrateFromV115 },
            { 116, migrateFromV116 },
            { 117, migrateFromV117 },
            { 118, migrateFromV118 },
            { 119, migrateFromV119 },
            { 120, migrateFromV120 },
            { 121, migrateFromV121 },
            { 122, migrateFromV122 },
        };

        Version version{};
        {
            auto transaction{ session.createWriteTransaction() };
            try
            {
                version = VersionInfo::getOrCreate(session)->getVersion();
                LMS_LOG(DB, INFO, "Database version = " << version << ", LMS binary version = " << LMS_DATABASE_VERSION);
            }
            catch (std::exception& e)
            {
                LMS_LOG(DB, ERROR, "Cannot get database version info: " << e.what());
                throw core::LmsException{ outdatedMsg };
            }

            if (version > LMS_DATABASE_VERSION)
                throw core::LmsException{ "Server binary outdated, please upgrade it to handle this database" };

            if (version < migrationFunctions.begin()->first)
                throw core::LmsException{ outdatedMsg };
        }

        if (version == LMS_DATABASE_VERSION)
            return std::nullopt;

        LMS_SCOPED_TRACE_DETAILED("Database", "MigrationStep");
        LMS_LOG(DB, INFO, "Migrating database from version " << version << " to " << version + 1 << "...");

        auto itMigrationFunc{ migrationFunctions.find(version) };
        if (itMigrationFunc == std::cend(migrationFunctions))
            throw core::LmsException{ "No code found to upgrade database!" };

        {
            auto transaction{ session.createWriteTransaction() };
            itMigrationFunc->second(session);
            VersionInfo::get(session).modify()->setVersion(version + 1);
        }
        ++version;

        LMS_LOG(DB, INFO, "Migration complete to version " << version);
        return version;
    }

    bool doDbMigration(Session& session)
    {
        LMS_SCOPED_TRACE_OVERVIEW("Database", "Migration");

        bool migrationPerformed{};
        while (doDbMigrationStep(session))
            migrationPerformed = true;

        return migrationPerformed;
    }
} // namespace lms::db::migration