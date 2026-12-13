// Tags of the chapters: a named version which does not move. The Original pane can show any of them, to compare the work with it,
// and one can become the original of the chapter.

#include "ui/app.h"
#include "ui/dialog_buttons.h"
#include <cstdio>
#include "common/i18n.h"
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <ctime>

void App::load_tags()
{
	const Doc* d = current_doc();
	_tags = d ? tags::list(d->dst_path) : std::vector<tags::Tag>();
	_tag_view = -1;
	show_last_tag();
}

// The Original pane comes on the last tag of the chapter, unless the original was changed after it (a tag or the work used as the original)
void App::show_last_tag()
{
	const Doc* d = current_doc();
	if (!d)
		return;
	for (int i = (int)_tags.size() - 1; i >= 0; i--)
		if (!_tags[(size_t)i].automatic)
		{
			// The tags live in a store, not in files of their own: their date is in the name (YYYYMMDD-HHMMSS-mmm)
			const std::string file = std::filesystem::u8path(_tags[(size_t)i].path).filename().u8string();
			std::tm tm = {};
			const bool ok = file.size() >= 15 && std::sscanf(file.c_str(), "%4d%2d%2d-%2d%2d%2d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) == 6;
			bool after = false;			// the original was changed after the tag
			if (ok)
			{
				tm.tm_year -= 1900;
				tm.tm_mon -= 1;
				tm.tm_isdst = -1;
				const std::time_t tagged = std::mktime(&tm);
				std::error_code ec;
				const auto changed = std::filesystem::last_write_time(std::filesystem::u8path(d->src_path), ec);
				if (!ec)
				{
					const auto sys = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(changed - std::filesystem::file_time_type::clock::now());
					after = std::chrono::system_clock::to_time_t(sys) > tagged + 1;
				}
			}
			if (ok && !after)
				show_tag(i);
			return;
		}
}

const std::string& App::last_tag(const Doc& d)
{
	auto it = _tag_marks.find(d.dst_path);
	if (it == _tag_marks.end())
	{
		const std::vector<tags::Tag> all = tags::list(d.dst_path);
		std::string name;
		for (const tags::Tag& t : all)
			if (!t.automatic)
				name = t.name;				// the copies of the originals are not a step of the work
		it = _tag_marks.emplace(d.dst_path, name).first;
	}
	return it->second;
}

void App::ask_tag()
{
	if (!current_doc())
		return;
	_tag_name[0] = 0;
	_open_tag = true;
}

// Tags the work on screen; it is saved first, so that the file and the tag agree
bool App::add_tag(const std::string& name)
{
	Doc* d = current_doc();
	if (!d || name.empty())
		return false;
	sync_dirty();							// the last changes may not be counted yet
	recheck_dirty();
	if (d->dirty && !save())
		return false;
	if (!tags::add(d->dst_path, name, editor_text(_dst.editor)))
	{
		status(i18n::fmt(TR("MSG_TAG_EXISTS"), name.c_str()));
		return false;
	}
	// A new tag starts a new series of changes: no pin, even if a deleted tag had the same name
	for (size_t i = _pins.size(); i-- > 0;)
		if (_pins[i].doc == d->rel + "|" + name)
			_pins.erase(_pins.begin() + (long)i);
	save_pins();
	_tags = tags::list(d->dst_path);
	_tag_view = -1;
	_tag_marks.erase(d->dst_path);
	show_tag((int)_tags.size() - 1);		// the new tag is what the work is now compared with
	status(i18n::fmt(TR("MSG_TAGGED"), name.c_str()));
	return true;
}

// Only the pane changes: no file is written
void App::show_tag(int index)
{
	const Doc* d = current_doc();
	if (!d || index < -1 || index >= (int)_tags.size() || _src_dirty)
		return;
	std::string text;
	if (index < 0)
		util::read_text(d->src_path, text);
	else
		text = tags::read(_tags[(size_t)index]);
	_tag_view = index;
	_edit_source = false;
	ImGuiProse::SetText(_src.editor, text.c_str());
	_src.md_version = -1;
	_diff_due = ImGui::GetTime();
	_seen_src_version = _seen_dst_version = -1;
}

void App::use_tag_as_original()
{
	const Doc* d = current_doc();
	if (!d || _tag_view < 0 || _tag_view >= (int)_tags.size())
		return;
	const int index = _tag_view;
	ask("DLG_TAG_USE_TITLE", i18n::fmt(TR("DLG_TAG_USE"), _tags[(size_t)index].name.c_str()), "TAG_USE", [this, index]()
	{
		Doc* doc = current_doc();
		if (!doc || index >= (int)_tags.size())
			return;
		const std::string text = tags::read(_tags[(size_t)index]);
		std::string original;
		util::read_text(doc->src_path, original);
		// The original which goes away is kept in a tag, unless a tag already holds this text
		auto plain = [](std::string s) { s.erase(std::remove(s.begin(), s.end(), '\r'), s.end()); return s; };
		bool kept = false;
		for (const tags::Tag& t : _tags)
			kept = kept || plain(tags::read(t)) == plain(original);
		if (!kept)
		{
			const std::string base = TR("TAG_INITIAL");
			std::string name = base;
			auto taken = [this](const std::string& n) { for (const tags::Tag& t : _tags) if (t.name == n) return true; return false; };
			for (int n = 2; taken(name); n++)
				name = base + " " + std::to_string(n);
			if (!tags::add(doc->dst_path, name, plain(original), true))
			{
				status(i18n::fmt(TR("MSG_SAVE_FAILED"), doc->src_path.c_str()));
				return;							// the original must not be lost
			}
		}
		if (!util::write_text(doc->src_path, text, doc->crlf))
		{
			status(i18n::fmt(TR("MSG_SAVE_FAILED"), doc->src_path.c_str()));
			return;
		}
		_saved_src = plain(text);			// written by Binote: not a change made by another program
		// The pins of the tag become those of the original; the ones of the previous original go away
		const std::string of_tag = doc->rel + "|" + _tags[(size_t)index].name;
		for (size_t i = _pins.size(); i-- > 0;)
			if (_pins[i].doc == doc->rel)
				_pins.erase(_pins.begin() + (long)i);
		for (Pin& p : _pins)
			if (p.doc == of_tag)
				p.doc = doc->rel;
		save_pins();
		_tags = tags::list(doc->dst_path);
		_tag_marks.erase(doc->dst_path);
		refresh_modified(doc);
		show_tag(-1);
		status(i18n::fmt(TR("MSG_TAG_USED"), doc->rel.c_str()));
	});
}

void App::delete_tag()
{
	if (_tag_view < 0 || _tag_view >= (int)_tags.size())
		return;
	const int index = _tag_view;
	ask("DLG_TAG_DELETE_TITLE", i18n::fmt(TR("DLG_TAG_DELETE"), _tags[(size_t)index].name.c_str()), "BTN_DELETE", [this, index]()
	{
		Doc* doc = current_doc();
		if (!doc || index >= (int)_tags.size())
			return;
		tags::remove(_tags[(size_t)index]);
		_tags = tags::list(doc->dst_path);
		_tag_marks.erase(doc->dst_path);
		show_tag(-1);
	});
}

// At the right of the title bar of the Original pane: previous / chosen version / next, and the menu of the tags
void App::draw_tag_controls(float right, float top, float height)
{
	const float button = height, combo = 170.0f, gap = 2.0f;
	const bool any = !_tags.empty();
	const float width = button + (any ? combo + 2.0f * button + 3.0f * gap : 0.0f);
	const ImVec2 start(right - width - 4.0f, top);
	ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(start.x - 6.0f, top), ImVec2(right, top + height), IM_COL32(40, 85, 150, 255));
	ImGui::SetCursorScreenPos(start);
	if (any)
	{
		ImGui::BeginDisabled(_src_dirty);
		ImGui::BeginDisabled(_tag_view < 0);
		if (ImGui::Button("<##tagprev", ImVec2(button, height)))
			show_tag(_tag_view - 1);
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", TR("TAG_PREV"));
		ImGui::SameLine(0.0f, gap);
		ImGui::SetNextItemWidth(combo);
		const std::string shown = _tag_view < 0 ? std::string(TR("TAG_ORIGINAL")) : _tags[(size_t)_tag_view].name;
		if (ImGui::BeginCombo("##tag", shown.c_str(), ImGuiComboFlags_HeightLarge))
		{
			if (ImGui::Selectable(TR("TAG_ORIGINAL"), _tag_view < 0))
				show_tag(-1);
			for (int i = 0; i < (int)_tags.size(); i++)
				if (ImGui::Selectable((_tags[(size_t)i].name + "   (" + _tags[(size_t)i].date + ")##t" + std::to_string(i)).c_str(), i == _tag_view))
					show_tag(i);
			ImGui::EndCombo();
		}
		ImGui::SameLine(0.0f, gap);
		ImGui::BeginDisabled(_tag_view + 1 >= (int)_tags.size());
		if (ImGui::Button(">##tagnext", ImVec2(button, height)))
			show_tag(_tag_view + 1);
		ImGui::EndDisabled();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", TR("TAG_NEXT"));
		ImGui::EndDisabled();
		ImGui::SameLine(0.0f, gap);
	}
	if (ImGui::Button("\xE2\x98\xB0##tagmenu", ImVec2(button, height)))
		ImGui::OpenPopup("##tags");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("%s", TR("TAG_MENU"));
	if (ImGui::BeginPopup("##tags"))
	{
		if (ImGui::MenuItem(TR("MENU_TAG")))
			ask_tag();
		if (ImGui::MenuItem(TR("TAG_USE"), nullptr, false, _tag_view >= 0))
			use_tag_as_original();
		if (ImGui::MenuItem(TR("TAG_DELETE"), nullptr, false, _tag_view >= 0))
			delete_tag();
		ImGui::EndPopup();
	}
}

void App::draw_tag_dialog()
{
	const std::string title = std::string(TR("TAG_TITLE")) + "###tagdialog";
	if (_open_tag)
	{
		ImGui::OpenPopup("###tagdialog");
		_open_tag = false;
	}
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
	if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;
	ImGui::TextUnformatted(TR("TAG_PROMPT"));
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 22.0f);
	const bool enter = ImGui::InputText("##tagname", _tag_name, sizeof(_tag_name), ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::BeginDisabled(_tag_name[0] == 0);
	center_buttons({ TR("TAG_ADD"), TR("BTN_CANCEL") });
	const bool ok = ImGui::Button(TR("TAG_ADD"));
	ImGui::EndDisabled();
	if ((ok || enter) && _tag_name[0] && add_tag(_tag_name))
		ImGui::CloseCurrentPopup();
	next_button();
	if (ImGui::Button(TR("BTN_CANCEL")) || ImGui::IsKeyPressed(ImGuiKey_Escape))
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
}

// The versions of the history and the tags of the chapter, newest first
std::vector<History::Snapshot> App::history_list(const std::string& key)
{
	std::vector<History::Snapshot> all = History::list(key);
	for (const tags::Tag& t : tags::list(key))
	{
		if (t.date.size() < 16)
			continue;
		History::Snapshot s;
		s.path = t.path;
		s.tag = true;
		s.label = t.date.substr(0, 16) + ":00  -  TAG : " + t.name;
		all.push_back(s);
	}
	auto stamp = [](const History::Snapshot& s) { return s.label.substr(0, 19); };
	std::stable_sort(all.begin(), all.end(), [&](const History::Snapshot& a, const History::Snapshot& b) { return stamp(a) > stamp(b); });
	return all;
}
