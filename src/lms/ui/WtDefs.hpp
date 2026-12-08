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

#include <Wt/WConfig.h>

#define LMS_WT_VERSION(series, major, minor) (((series) << 24) | ((major) << 16) | ((minor) << 8))

#define LMS_WT_HAS_FAVICON (WT_VERSION >= LMS_WT_VERSION(4, 13, 0))
#define LMS_WT_HAS_THEME_COLOR_MODE (WT_VERSION >= LMS_WT_VERSION(4, 14, 0))
#define LMS_WT_HAS_THEME_FUNCTIONAL_STYLING (WT_VERSION >= LMS_WT_VERSION(4, 12, 1))
