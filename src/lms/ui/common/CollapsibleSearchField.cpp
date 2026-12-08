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

#include "CollapsibleSearchField.hpp"

#include "SearchField.hpp"

namespace lms::ui
{
    CollapsibleSearchField::CollapsibleSearchField(const Wt::WString& placeholder)
        : Template{ Wt::WString::tr("Lms.collapsible-search-field.template") }
    {
        bindString("title", placeholder, Wt::TextFormat::Plain);

        SearchField* field{ bindNew<SearchField>("edit") };
        field->setPlaceholderText(placeholder);
        field->searchChanged.connect(this, [this](const Wt::WString& text) {
            searchChanged.emit(text);
        });

        // In the browser, with no server round trip, to please all browsers
        doJavaScript("LMS.setupCollapsibleSearchField(" + jsRef() + ")");
    }
} // namespace lms::ui
