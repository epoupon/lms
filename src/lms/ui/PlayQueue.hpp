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

#pragma once

#include <optional>
#include <span>

#include <Wt/WCheckBox.h>
#include <Wt/WContainerWidget.h>
#include <Wt/WTemplate.h>
#include <Wt/WText.h>

#include "core/TaggedType.hpp"

#include "database/Types.hpp"
#include "database/objects/PlayQueueId.hpp"
#include "database/objects/TrackId.hpp"
#include "database/objects/TrackListId.hpp"

#include "common/Template.hpp"

namespace lms::db
{
    class Track;
    class TrackListEntry;
} // namespace lms::db

namespace lms::ui
{
    class Filters;
    class InfiniteScrollingContainer;

    class PlayQueue : public Template
    {
    public:
        PlayQueue(Filters& filters);

        using ResetNextPlayPos = core::TaggedBool<struct ResetNextPlayPosTag>;

        void play(std::span<const db::TrackId> trackIds);
        void playNext(std::span<const db::TrackId> trackIds);
        void playShuffled(std::span<const db::TrackId> trackIds);
        void playOrAddLast(std::span<const db::TrackId> trackIds); // play if queue empty, otherwise just add last
        void playAtIndex(std::span<const db::TrackId> trackIds, std::size_t index);

        // play the next track in the queue
        void playNext();

        // play the previous track in the queue
        void playPrevious();

        // Signal emitted when a track is to be load(and optionally played)
        Wt::Signal<db::TrackId, bool /*play*/, float /* replayGain */> trackSelected;

        // Signal emitted when track is unselected (has to be stopped)
        Wt::Signal<> trackUnselected;

        // Signal emitted when track count changed
        Wt::Signal<std::size_t> trackCountChanged;

        void onPlaybackEnded();

        std::size_t getCapacity() const { return _capacity; }
        std::size_t getCount();

    private:
        void initPlayQueue();
        void saveCurrentIndex(std::size_t index);

        void notifyAddedTracks(std::size_t nbAddedTracks) const;
        std::vector<db::TrackListEntry> getEntries(db::Range range) const;
        std::optional<db::TrackListEntry> getEntry(std::size_t pos) const;
        bool isFull() const;

        void clearTracks();
        void enqueueTracks(std::span<const db::TrackId> trackIds);
        std::vector<db::TrackId> getAndClearTracksFrom(std::size_t pos);
        void advanceTrack(ResetNextPlayPos resetNextPlayPos);
        void addSome();
        void addEntry(const db::TrackListEntry& entry);
        void enqueueRadioTracksIfNeeded();
        void enqueueRadioTracks();
        void updateInfo();
        void updateCurrentTrack(bool selected);
        bool isRepeatAllSet() const;
        bool isRadioModeSet() const;

        void loadTrack(std::size_t pos, bool play, ResetNextPlayPos resetNextPlayPos = ResetNextPlayPos{ true });
        void stop();

        std::optional<float> getReplayGain(std::size_t pos, const db::Track& track) const;
        void refreshReplayGain();
        void saveAsTrackList();

        void exportToNewTrackList(const Wt::WString& name);
        void exportToTrackList(db::TrackListId trackList);

        const std::size_t _capacity;
        static inline constexpr std::size_t _batchSize{ 30 };

        Filters& _filters;
        bool _mediaPlayerSettingsLoaded{};
        db::PlayQueueId _playQueueId{};
        db::TrackListId _trackListId{};
        InfiniteScrollingContainer* _entriesContainer{};
        Wt::WText* _nbTracks{};
        Wt::WText* _duration{};
        Wt::WCheckBox* _repeatBtn{};
        Wt::WCheckBox* _radioBtn{};
        std::optional<std::size_t> _trackPos;    // current track position, if set
        std::optional<std::size_t> _nextPlayPos; // where the next "play next" insertion happens, if set
        bool _isTrackSelected{};
    };

} // namespace lms::ui
