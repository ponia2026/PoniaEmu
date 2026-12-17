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

// On the Allwinner boxes the HDMI output can come up flagged as "limited range" while the panel (or the HDMI capture
// stick in between) expects full range: blacks are lifted and whites go pale, and the whole screen looks washed out.
// The flag is refreshed only when the pixel format is switched, and the ROM never does that on its own, so it is
// limited again after every cold boot. This switches the format twice (yuv444 -> rgb) through the su these boxes ship,
// which leaves the output at full range. It does nothing when the range is already full, and nothing at all on devices
// without the Allwinner display node.
void fix_hdmi_range_if_needed();

} // namespace android
