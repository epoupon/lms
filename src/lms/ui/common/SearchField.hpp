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

#pragma once

#include <Wt/WJavaScript.h>
#include <Wt/WLineEdit.h>
#include <Wt/WSignal.h>
#include <Wt/WString.h>

namespace lms::ui
{
    // Emits searchChanged once typing pauses rather than on each key
    class SearchField : public Wt::WLineEdit
    {
    public:
        SearchField();

        Wt::Signal<Wt::WString> searchChanged;

    private:
        Wt::JSignal<> _textChanged;
    };
} // namespace lms::ui
