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

#include <optional>

#include "database/objects/TrackFeedback.hpp"
#include "database/objects/TrackFeedbackBackendSync.hpp"

#include "Common.hpp"

namespace lms::db::tests
{
    using ScopedTrackFeedback = ScopedEntity<db::TrackFeedback>;
    using ScopedTrackFeedbackBackendSync = ScopedEntity<db::TrackFeedbackBackendSync>;

    TEST_F(DatabaseFixture, TrackFeedbackBackendSync_getCountByParameters)
    {
        ScopedTrack track{ session };
        ScopedUser user1{ session, "MyUser1" };
        ScopedUser user2{ session, "MyUser2" };
        ScopedTrackFeedback trackFeedback1{ session, track.getId(), user1.getId() };
        ScopedTrackFeedback trackFeedback2{ session, track.getId(), user2.getId() };

        ScopedTrackFeedbackBackendSync sync1{ session, trackFeedback1.getId(), FeedbackBackend::ListenBrainz };
        ScopedTrackFeedbackBackendSync sync2{ session, trackFeedback2.getId(), FeedbackBackend::ListenBrainz };
        {
            auto transaction{ session.createWriteTransaction() };
            std::optional<TrackFeedbackBackendSync> updatedSync2{ sync2.get() };
            updatedSync2->setSyncState(SyncState::Synchronized);
            TrackFeedbackBackendSync::update(session, *updatedSync2);
        }

        {
            auto transaction{ session.createReadTransaction() };

            EXPECT_EQ(TrackFeedbackBackendSync::getCount(session, TrackFeedbackBackendSync::FindParameters{}.setBackend(FeedbackBackend::ListenBrainz)), 2);
            EXPECT_EQ(TrackFeedbackBackendSync::getCount(session, TrackFeedbackBackendSync::FindParameters{}.setUser(user1.getId()).setBackend(FeedbackBackend::ListenBrainz)), 1);
            EXPECT_EQ(TrackFeedbackBackendSync::getCount(session, TrackFeedbackBackendSync::FindParameters{}.setUser(user1.getId()).setSyncState(SyncState::PendingAdd)), 1);
            EXPECT_EQ(TrackFeedbackBackendSync::getCount(session, TrackFeedbackBackendSync::FindParameters{}.setUser(user1.getId()).setSyncState(SyncState::Synchronized)), 0);
            EXPECT_EQ(TrackFeedbackBackendSync::getCount(session, TrackFeedbackBackendSync::FindParameters{}.setUser(user2.getId()).setSyncState(SyncState::Synchronized)), 1);
        }
    }
} // namespace lms::db::tests
