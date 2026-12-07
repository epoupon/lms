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

#include <memory>

#include <Wt/WTemplate.h>

#include "PlayQueueController.hpp"

namespace Wt
{
    class WLineEdit;
}

namespace lms::ui
{
    class Filters;
    class PlayQueue;

    class Explore : public Wt::WTemplate
    {
    public:
        Explore(std::unique_ptr<Filters> ownedFilters, PlayQueue& playQueue, Wt::WLineEdit& searchEdit);

    private:
        PlayQueueController _playQueueController;
    };
} // namespace lms::ui
