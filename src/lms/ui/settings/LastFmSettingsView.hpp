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

#include <Wt/WContainerWidget.h>
#include <Wt/WTemplate.h>
#include <Wt/WTimer.h>

namespace lms::ui
{
    class LastFmSettingsView : public Wt::WContainerWidget
    {
    public:
        LastFmSettingsView();

    private:
        void refreshView();
        void refreshForm();
        void refreshAccountCard();
        void updateAccountCardVisibility();
        void addSyncCard();
        void refreshSyncCard();
        void showLinkModal();

        Wt::WTemplate* _accountCard{};
        Wt::WTemplate* _syncCard{};
        Wt::WTemplate* _listensSection{};
        Wt::WTimer _syncRefreshTimer;
    };
} // namespace lms::ui
