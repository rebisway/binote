// Binote - www.rebisway.com - contact@rebisway.com
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

// Binote - buttons of the dialog boxes

#pragma once
#ifndef _DIALOG_BUTTONS_H
#define _DIALOG_BUTTONS_H

#include <imgui.h>
#include <algorithm>
#include <initializer_list>

// Space between two buttons of a dialog box
inline float button_gap()
{
	return ImGui::GetFontSize() * 1.5f;
}

// Called between two buttons of a row, in place of ImGui::SameLine()
inline void next_button()
{
	ImGui::SameLine(0.0f, button_gap());
}

// Called before the first button of a row: the row is centred in the window. min_width: the buttons which are given a width.
inline void center_buttons(std::initializer_list<const char*> labels, float min_width = 0.0f)
{
	const ImGuiStyle& style = ImGui::GetStyle();
	float total = 0.0f;
	for (const char* label : labels)
		total += std::max(ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.0f, min_width);
	total += button_gap() * (float)(labels.size() - 1);
	ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (ImGui::GetContentRegionAvail().x - total) * 0.5f));
}

#endif
