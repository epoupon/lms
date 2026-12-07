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

#include <Wt/WSignal.h>
#include <Wt/WString.h>

#include "Template.hpp"

namespace lms::ui
{
    // A search button that turns into a field when clicked, the field stays open while it holds text
    class CollapsibleSearchField : public Template
    {
    public:
        CollapsibleSearchField(const Wt::WString& placeholder);

        Wt::Signal<Wt::WString> searchChanged;
    };
} // namespace lms::ui
