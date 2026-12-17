// Pegasus Frontend
// Copyright (C) 2017-2019  Mátyás Mustoha
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.


#pragma once


namespace android {

// On the Allwinner boxes the HDMI output can come up flagged as "limited range" while the panel expects full range.
// Measurements on a P3 (2026-12-17) showed that the flag does not change the pixel data at all: the driver always sends
// full range, and a capture stick in between decides what to do with it. So this changes nothing on such a setup; it is
// kept because a sink that does read the AVI range (a TV) gets the matching flag this way.
// The switch refreshes the flag only (yuv444 -> rgb), through the su these boxes ship.
void fix_hdmi_range_if_needed();

} // namespace android
