// PoniaEmu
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

namespace platform {
// A crash on a console without a debugger leaves only "Segmentation fault" behind, which says nothing
// about where it happened. This prints the stack of the thread that died to the log (stderr) and then
// lets the signal through, so the exit code stays the same as before.
void install_crash_handler();
} // namespace platform
