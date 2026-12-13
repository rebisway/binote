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

// Binote - the application: documents, panes, dialogs

#include "ui/app.h"
#include "ui/shortcuts.h"
#include <cstring>
#include <functional>
#include "project/search.h"
#include "common/i18n.h"
#include "common/dialog.h"
#include "common/json.h"
#include "script/pyscript.h"
#include "common/logger.h"
#include <cmath>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <map>
#include <filesystem>

namespace fs = std::filesystem;

static const char* ACCENT_NAMES[] = { "Jaune", "Vert", "Bleu", "Rose", "Orange" };

//-----------------------------------------------------------------------------
// Construction
//-----------------------------------------------------------------------------

// Loads the settings, the language of the interface and the spelling dictionary, creates the two editors and their Markdown previews
App::App(GLFWwindow* window) : _window(window)
{
	_s.load();
	shortcuts::Load(_s.shortcuts);
	i18n::load(_s.language);
	_spell.load();
	_applied_font_size = _s.font_size;
	_applied_ui_font_size = _s.ui_font_size;
	_applied_fonts = _s.ui_font + "|" + _s.editor_font + "|" + _s.mono_font + "|" + _s.charmap_font + "|" + _s.cjk_font;
	_src.is_source = true;
	_src.preview = _s.preview_source;
	_dst.preview = _s.preview_destination;
	_find_case = _s.find_case;
	_goto_kind = _s.goto_kind;
	_snapshot_only_changes = _s.history_only_changes;
	_src.editor = ImGuiProse::CreateEditor();
	_dst.editor = ImGuiProse::CreateEditor();
	_src.md = ImGuiMd::CreateDocument();
	_dst.md = ImGuiMd::CreateDocument();
	_src.config.ReadOnly = true;
	_dst.config.TypedCallback = App::typed_callback;
	_dst.config.UserData = this;
	_diagrams = ImGuiMdDiagrams::CreateCache();
	_active = &_dst;
}

// Frees the editors, the previews and the script editor
App::~App()
{
	free_script_editor();
	pyscript::finalize();
	ImGuiProse::DestroyEditor(_src.editor);
	ImGuiProse::DestroyEditor(_dst.editor);
	ImGuiMd::DestroyDocument(_src.md);
	ImGuiMd::DestroyDocument(_dst.md);
	ImGuiMdDiagrams::DestroyCache(_diagrams);
}

// True once when a font size setting changed: the host (main.cpp) then rebuilds the font atlas
bool App::font_size_changed()
{
	const std::string fonts = _s.ui_font + "|" + _s.editor_font + "|" + _s.mono_font + "|" + _s.charmap_font + "|" + _s.cjk_font;
	if (_applied_font_size == _s.font_size && _applied_ui_font_size == _s.ui_font_size && _applied_fonts == fonts)
		return false;
	_applied_fonts = fonts;
	_applied_font_size = _s.font_size;
	_applied_ui_font_size = _s.ui_font_size;
	return true;
}

// Shows a message in the status bar for a few seconds
void App::status(const std::string& text)
{
	_status = text;
	_status_until = ImGui::GetTime() + 6.0;
	Logger::log(text);
}

// True when the current document has unsaved changes (destination, or source when it is edited)
bool App::dirty() const
{
	return _has_project && _cur >= 0 && _cur < (int)_project.docs.size() && _project.docs[_cur].dirty;
}

// Called when the window closes
void App::shutdown()
{
	save_state();
}

// Where the person was in the project: reopened at the next start
void App::remember_position()
{
	Doc* d = current_doc();
	if (!d || !_has_project || _restore_frames > 0)		// the chapter is not back at its place yet
		return;
	ImGuiProseEditor* ed = outline_pane()->editor;
	const ImGuiProsePos caret = ImGuiProse::GetCaret(ed);
	if (util::Recent* r = _s.find_recent(_project.is_folder ? _project.source_root : _project.docs[0].src_path))
	{
		r->last_doc = d->rel;
		r->last_line = caret.Line;
	}
	const ImGuiProseScrollAnchor view = ImGuiProse::GetScrollAnchor(ed);
	Position p;
	p.line = caret.Line;
	p.column = caret.Column;
	p.paragraph = view.Paragraph;
	p.fraction = view.Fraction;
	const auto old = _positions.find(d->rel);
	if (old != _positions.end() && old->second.line == p.line && old->second.column == p.column && old->second.paragraph == p.paragraph && std::fabs(old->second.fraction - p.fraction) < 0.001f)
		return;
	_positions[d->rel] = p;
	write_positions();
}

// One chapter per line: relative path | line | column | paragraph at the top of the view | part of it above the view
void App::load_positions()
{
	_positions.clear();
	std::string text;
	if (!util::read_text(_project.meta_path("binote.positions"), text))
		return;
	for (const std::string& line : util::split_lines(text))
	{
		const size_t bar = line.find('|');
		Position p;
		if (bar != std::string::npos && std::sscanf(line.c_str() + bar + 1, "%d|%d|%d|%f", &p.line, &p.column, &p.paragraph, &p.fraction) == 4)
			_positions[line.substr(0, bar)] = p;
	}
}

void App::write_positions()
{
	// Never creates the data folder: it may have just been deleted
	if (!_has_project || !util::is_directory(util::parent_path(_project.meta_path("binote.positions"))))
		return;
	std::string text;
	for (const auto& e : _positions)
	{
		char numbers[96];
		std::snprintf(numbers, sizeof(numbers), "|%d|%d|%d|%.4f", e.second.line, e.second.column, e.second.paragraph, e.second.fraction);
		text += e.first + numbers + "\n";
	}
	util::write_text(_project.meta_path("binote.positions"), text);
}

// The position is applied once the chapter is compared and laid out (facing paragraphs include empty space): applied earlier, the scroll
// would be limited by the previous text, or moved by that space
void App::restore_position(const Position& p)
{
	_restore = p;
	_restore_frames = 4;
}

// The text may have changed since (another program, an update): the position is kept inside it
void App::apply_restore()
{
	if (_restore_frames <= 0 || _diff_due >= 0.0 || --_restore_frames > 0 || !current_doc())
		return;
	Pane* pane = outline_pane();
	const int line = std::max(1, std::min(_restore.line, ImGuiProse::GetLineCount(pane->editor)));
	int length = 0;
	const char* text = ImGuiProse::GetLine(pane->editor, line, &length);
	int column = std::max(0, std::min(_restore.column, length));
	while (column > 0 && column < length && (text[column] & 0xC0) == 0x80)
		column--;							// not inside a character
	ImGuiProse::SetCaret(pane->editor, ImGuiProsePos(line, column), false);
	const ImGuiProseScrollAnchor view(_restore.paragraph, _restore.fraction);
	ImGuiProse::SetScrollAnchor(pane->editor, view);		// the other pane follows (synchronized scrolling), through the facing paragraphs
}

// Remembers the position in the project and saves the settings
void App::save_state()
{
	remember_position();
	_s.save();
}

//-----------------------------------------------------------------------------
// Text helpers
//-----------------------------------------------------------------------------

// The whole text of an editor, lines joined by \n
std::string App::editor_text(ImGuiProseEditor* editor)
{
	ImVector<char> buf;
	ImGuiProse::GetText(editor, &buf);
	return std::string(buf.Data, buf.Size > 0 ? buf.Size - 1 : 0);
}

// The lines of an editor, without their line breaks
std::vector<std::string> App::editor_lines(ImGuiProseEditor* editor)
{
	std::vector<std::string> lines;
	const int n = ImGuiProse::GetLineCount(editor);
	lines.reserve(n);
	for (int i = 1; i <= n; i++)
	{
		int len = 0;
		const char* s = ImGuiProse::GetLine(editor, i, &len);
		lines.emplace_back(s, len);
	}
	return lines;
}

// The paragraphs of an editor: the lines which are not blank
std::vector<std::string> App::paragraphs(ImGuiProseEditor* editor)
{
	std::vector<std::string> list;
	const int n = ImGuiProse::GetParagraphCount(editor);
	for (int p = 1; p <= n; p++)
	{
		int len = 0;
		const char* s = ImGuiProse::GetLine(editor, ImGuiProse::GetLineOfParagraph(editor, p), &len);
		while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t'))
			len--;
		list.emplace_back(s, len);
	}
	return list;
}

//-----------------------------------------------------------------------------
// Projects and documents
//-----------------------------------------------------------------------------

// Runs an action which would lose the unsaved changes (open, quit...): saves first, or asks, according to the settings
void App::guard(std::function<void()> action)
{
	sync_dirty();
	if (!dirty())
	{
		action();
		return;
	}
	if (_s.autosave_on_switch)
	{
		if (save())
			action();
		return;
	}
	_after_confirm = action;
	{ char b[512]; snprintf(b, sizeof(b), TR("CONFIRM_SAVE_CHANGED"), current_doc()->rel.c_str()); _confirm_text = b; }
	_open_confirm = true;
}

// Opens a single file as a project; the destination is the one remembered for that file unless one is given
bool App::open_file_path(const std::string& path, const std::string& destination)
{
	std::string dest = destination;
	if (dest.empty())
		for (const util::Recent& r : _s.recents)
			if (r.source == path)
				dest = r.destination;
	return open_file_now(path);
}

bool App::open_file_now(const std::string& path)
{
	guard([this, path]() {
		Project p;
		if (!Project::open_file(path, "", p))
		{
			status(i18n::fmt(TR("MSG_FILE_NOT_FOUND"), path.c_str()));
			return;
		}
		set_project(std::move(p));
	});
	return true;
}

// Opens a folder of chapters. The files of the folder are the work, a copy of each one is kept in the hidden folder .src.
bool App::open_folder_path(const std::string& path, const std::string& destination)
{
	(void)destination;
	if (!util::is_directory(path))
	{
		status(i18n::fmt(TR("MSG_FOLDER_NOT_FOUND"), path.c_str()));
		return false;
	}
	return open_folder_now(path);
}

bool App::open_folder_now(const std::string& path)
{
	guard([this, path]() {
		Project p;
		if (!Project::open_folder(path, "", p) || p.docs.empty())
		{
			status(TR("MSG_NO_FILES"));
			return;
		}
		set_project(std::move(p));
	});
	return true;
}

// Makes a project the current one: reads the headings of every chapter, loads goals, notes and pins, reopens where it was left
void App::set_project(Project&& p)
{
	_force_reading = false;
	_project = std::move(p);
	_has_project = true;
	History::set_root(_project.meta_dir.empty() ? std::string() : util::combine(_project.meta_dir, "history"), _project.source_root);
	_project.update_modified();
	_project_words = -1;
	_chapter_words.clear();
	load_goals();
	load_notes();
	load_pins();
	_cur = -1;
	_tag_marks.clear();
	load_positions();
	read_headings();
	// Reopen at the chapter and the line where the project was left
	const std::string key = _project.is_folder ? _project.source_root : _project.docs[0].src_path;
	std::string last_doc;
	int last_line = 0;
	if (const util::Recent* old = _s.find_recent(key))
	{
		last_doc = old->last_doc;
		last_line = old->last_line;
	}
	_s.add_recent(key, _project.is_folder ? _project.dest_root : _project.docs[0].dst_path);
	if (!_project.is_folder)
		if (const util::Recent* r = _s.find_recent(key); r && !r->language.empty())
			_project.language = r->language;
	if (_spell.code() != _project.language)
	{
		_spell.load(_project.language);
		_diff_due = ImGui::GetTime();
	}
	int index = 0;
	bool found = false;
	for (int i = 0; i < (int)_project.docs.size(); i++)
		if (!last_doc.empty() && _project.docs[i].rel == last_doc)
		{
			index = i;
			found = true;
		}
	// The stored position of the chapter, when there is one, is more precise than the line of the list of recent projects
	open_doc(index, found && !_positions.count(_project.docs[index].rel) ? last_line : 0);
}

// Headings of every chapter (the work if it exists, else the original)
void App::read_headings()
{
	for (Doc& d : _project.docs)
	{
		std::string text;
		if (!(util::exists(d.dst_path) && util::read_text(d.dst_path, text)))
			util::read_text(d.src_path, text);
		d.headings = parse_headings(util::split_lines(text), d.is_markdown());
	}
}

// Moves a chapter to the place of another one (drag and drop in the tree); the chapter on screen stays the same
void App::reorder_doc(int from, int to)
{
	if (!_has_project || !_project.is_folder || from == to)
		return;
	const std::string current = _cur >= 0 && _cur < (int)_project.docs.size() ? _project.docs[_cur].rel : std::string();
	_project.move_to(from, to);
	for (int i = 0; i < (int)_project.docs.size(); i++)
		if (_project.docs[i].rel == current)
			_cur = i;
}

// Reads the folder again: files added, removed or renamed outside Binote. The chapter on screen is kept, with its unsaved changes.
void App::refresh_project()
{
	if (!_has_project || !_project.is_folder)
		return;
	const std::string current = _cur >= 0 && _cur < (int)_project.docs.size() ? _project.docs[_cur].rel : std::string();
	const bool dirty = _cur >= 0 && _cur < (int)_project.docs.size() && _project.docs[_cur].dirty;
	const bool crlf = _cur >= 0 && _cur < (int)_project.docs.size() && _project.docs[_cur].crlf;
	_project.refresh();
	read_headings();
	_project_words = -1;
	_chapter_words.clear();
	int index = -1;
	for (int i = 0; i < (int)_project.docs.size(); i++)
		if (_project.docs[i].rel == current)
			index = i;
	if (index >= 0)
	{
		_cur = index;
		_project.docs[index].dirty = dirty;
		_project.docs[index].crlf = crlf;
	}
	else if (!_project.docs.empty())
	{
		_cur = -1;								// the chapter on screen is gone: open the first one
		open_doc(0);
	}
	status(TR("MSG_TREE_REFRESHED"));
}

// Takes a chapter out of the project: the files stay in the folder, but the chapter is not listed, exported, searched or counted any more
void App::exclude_doc(int index)
{
	if (!_has_project || !_project.is_folder || index < 0 || index >= (int)_project.docs.size())
		return;
	if (_project.docs.size() < 2)
	{
		status(TR("MSG_EXCLUDE_LAST"));
		return;
	}
	auto apply = [this, index]()
	{
		const std::string rel = _project.docs[index].rel;
		const bool was_current = index == _cur;
		if (!_project.exclude(index))
			return;
		_project_words = -1;
		_chapter_words.clear();
		if (was_current)
			open_doc(std::min(index, (int)_project.docs.size() - 1));
		else if (index < _cur)
			_cur--;
		status(i18n::fmt(TR("MSG_EXCLUDED"), rel.c_str()));
	};
	if (index == _cur)
		guard(apply);					// the chapter on screen: ask about unsaved changes first
	else
		apply();
}

// Puts an excluded file back in the project, at the end
void App::include_doc(const std::string& rel)
{
	if (!_has_project || !_project.is_folder)
		return;
	guard([this, rel]()
	{
		const std::string current = _cur >= 0 && _cur < (int)_project.docs.size() ? _project.docs[_cur].rel : std::string();
		_project.include_again(rel);
		read_headings();
		_project_words = -1;
		_chapter_words.clear();
		int index = 0;
		for (int i = 0; i < (int)_project.docs.size(); i++)
			if (_project.docs[i].rel == current)
				index = i;
		open_doc(index);
		status(i18n::fmt(TR("MSG_INCLUDED"), rel.c_str()));
	});
}

// Goes to a chapter (or to a line of the current one), after the guard for unsaved changes
void App::request_open_doc(int index, int line)
{
	if (index == _cur)
	{
		if (line > 0)
		{
			Pane* p = outline_pane();
			ImGuiProse::SetCaret(p->editor, ImGuiProsePos(line, 0));
			ImGuiProse::ScrollToLine(p->editor, line, 0.1f);
		}
		return;
	}
	guard([this, index, line]() { open_doc(index, line); });
}

// Loads a chapter in both panes. The destination is a copy of the source until it is saved the first time.
bool App::open_doc(int index, int line)
{
	if (!_has_project || index < 0 || index >= (int)_project.docs.size())
		return false;
	remember_position();
	_restore_frames = 0;
	Doc& d = _project.docs[index];
	std::string src_text, dst_text;
	bool crlf = false;
	util::read_text(d.src_path, src_text, &crlf);
	const bool existed = util::exists(d.dst_path);
	if (existed)
		util::read_text(d.dst_path, dst_text);
	else
		dst_text = src_text;
	d.crlf = crlf;
	d.dirty = false;
	_saved_dst = dst_text;
	_saved_dst.erase(std::remove(_saved_dst.begin(), _saved_dst.end(), '\r'), _saved_dst.end());
	_saved_src = src_text;
	_dirty_recheck = -1.0;
	_dirty_version = -1;
	_cur = index;
	ImGuiProse::SetText(_src.editor, src_text.c_str());
	ImGuiProse::SetText(_dst.editor, dst_text.c_str());
	_src.md_version = _dst.md_version = -1;
	_s.markdown = d.is_markdown();
	load_tags();
	_current_para = _last_para = 0;
	refresh_headings();
	_diff_due = ImGui::GetTime();
	_seen_src_version = _seen_dst_version = -1;
	if (line > 0)
	{
		Pane* p = outline_pane();
		ImGuiProse::SetCaret(p->editor, ImGuiProsePos(line, 0));
		ImGuiProse::ScrollToLine(p->editor, line, 0.1f);
		// Same line at the top of the other pane (the texts are the same at this point): the panes stay aligned
		if (!reading() && _s.sync_scroll)
			ImGuiProse::ScrollToLine((p == &_dst ? _src : _dst).editor, line, 0.1f);
	}
	else if (const auto at = _positions.find(d.rel); at != _positions.end())
		restore_position(at->second);
	status(d.rel + (existed ? std::string() : std::string("  ") + TR("STATUS_COPY_NOT_SAVED")));
	return true;
}

// Writes every chapter in one file (destination when it exists, else source)
bool App::merge_files(const std::string& path)
{
	std::string all;
	for (int i = 0; i < (int)_project.docs.size(); i++)
	{
		if (_project.docs[i].annex)
			continue;
		std::string text;
		if (i == _cur)
			text = editor_text(_dst.editor);
		else if (!(util::exists(_project.docs[i].dst_path) && util::read_text(_project.docs[i].dst_path, text)))
			util::read_text(_project.docs[i].src_path, text);
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
			text.pop_back();
		if (!all.empty())
			all += "\n\n";
		all += text;
	}
	all += "\n";
	if (!util::write_text(path, all, false))
	{
		status(i18n::fmt(TR("MSG_SAVE_FAILED"), path.c_str()));
		return false;
	}
	note_written_file(path);
	status(i18n::fmt(TR("MSG_SAVED"), path.c_str()));
	return true;
}

// Saves the destination (and the source when it was edited). A snapshot of the previous version goes to the history.
bool App::save()
{
	Doc* d = current_doc();
	if (!d)
		return true;
	if (check_disk())
		return false;						// another program wrote the file: reload or keep first, nothing is overwritten
	if (reading() && _edit_source)
	{
		if (!util::write_text(d->src_path, editor_text(_src.editor), d->crlf))
		{
			status(i18n::fmt(TR("MSG_SAVE_FAILED"), d->src_path.c_str()));
			return false;
		}
		_src_dirty = false;
		_saved_src = editor_text(_src.editor);
		_saved_src.erase(std::remove(_saved_src.begin(), _saved_src.end(), '\r'), _saved_src.end());
		refresh_modified(d);
		status(i18n::fmt(TR("MSG_SAVED"), d->src_path.c_str()));
		return true;
	}
	const std::string text = editor_text(_dst.editor);
	if (!util::write_text(d->dst_path, text, d->crlf))
	{
		status(i18n::fmt(TR("MSG_SAVE_FAILED"), d->dst_path.c_str()));
		return false;
	}
	History::add(d->dst_path, text, "save");
	d->dirty = false;
	_saved_dst = text;
	_saved_dst.erase(std::remove(_saved_dst.begin(), _saved_dst.end(), '\r'), _saved_dst.end());
	refresh_modified(d);
	remember_position();
	status(i18n::fmt(TR("MSG_SAVED"), d->dst_path.c_str()));
	return true;
}

// Saves the destination of the current chapter under another name
bool App::save_as(const std::string& path)
{
	Doc* d = current_doc();
	if (!d || _project.is_folder)
		return false;
	d->dst_path = path;
	if (!util::read_text(path, _saved_dst))		// the file chosen is replaced: it is not a change made by another program
		_saved_dst = _saved_src;
	return save();
}

// Starts the rewrite again: the destination becomes a copy of the source
void App::reset_dest_from_source()
{
	if (!current_doc())
		return;
	// A tag may be on screen in place of the original: the original is read from its file then
	std::string text = editor_text(_src.editor);
	if (_tag_view >= 0)
		util::read_text(current_doc()->src_path, text);
	const int last = ImGuiProse::GetLineCount(_dst.editor);
	int len = 0;
	ImGuiProse::GetLine(_dst.editor, last, &len);
	ImGuiProse::Replace(_dst.editor, ImGuiProsePos(1, 0), ImGuiProsePos(last, len), text.c_str());
}

// Reads the headings of the active text again, for the outline tree
void App::refresh_headings()
{
	Pane* p = outline_pane();
	_headings = parse_headings(editor_lines(p->editor), _s.markdown);
	if (Doc* d = current_doc())
		d->headings = _headings;
	_outline_due = -1.0;
}

// Asked by the window loop: false while a confirmation is shown, so the window stays open
bool App::can_close()
{
	if (!dirty() || _quit_requested)
		return true;
	_after_confirm = [this]() { _quit_requested = true; };
	{ char b[512]; snprintf(b, sizeof(b), TR("CONFIRM_SAVE_BEFORE_QUIT"), current_doc()->rel.c_str()); _confirm_text = b; }
	_open_confirm = true;
	return false;
}

//-----------------------------------------------------------------------------
// Typography
//-----------------------------------------------------------------------------

// Called by the editor after each typed character: French typography (spaces, guillemets, apostrophes, ellipsis)
void App::typed_callback(ImGuiProseEditor* editor, const char* typed, void* user_data)
{
	App* app = (App*)user_data;
	// A language without a profile of its own only has the curly quotes
	if (!app->_s.auto_typography || (!typography::has_profile() && !(app->_s.quote_style == 2 && typed[0] == '"' && typed[1] == 0)))
		return;
	const ImGuiProsePos caret = ImGuiProse::GetCaret(editor);
	int len = 0;
	const char* line = ImGuiProse::GetLine(editor, caret.Line, &len);
	const std::string before(line, std::min(caret.Column, len));
	if (app->_s.markdown)
	{
		// Not in a code block or a code span
		bool fence = false;
		for (int i = 1; i < caret.Line; i++)
		{
			int l = 0;
			const char* s = ImGuiProse::GetLine(editor, i, &l);
			int a = 0;
			while (a < l && (s[a] == ' ' || s[a] == '\t'))
				a++;
			if (l - a >= 3 && (strncmp(s + a, "```", 3) == 0 || strncmp(s + a, "~~~", 3) == 0))
				fence = !fence;
		}
		if (fence || std::count(before.begin(), before.end(), '`') % 2 == 1)
			return;
	}
	const typography::Typed t = typography::on_typed(typed, before);
	if (!t.valid)
		return;
	ImGuiProse::Replace(editor, ImGuiProsePos(caret.Line, t.start), ImGuiProsePos(caret.Line, t.start + t.length), t.text.c_str());
	ImGuiProse::SetCaret(editor, ImGuiProsePos(caret.Line, t.start + (int)t.text.size() + t.caret_extra), false);
}

// Applies the typography of the language to the selection, or to the whole destination
void App::fix_typography(bool whole, bool simplify)
{
	if (!simplify && !typography::has_profile())
	{
		status(TR("MSG_TYPO_FRENCH_ONLY"));
		return;
	}
	ImGuiProseEditor* ed = _dst.editor;
	const ImGuiProsePos caret = ImGuiProse::GetCaret(ed);
	if (whole)
	{
		const std::string text = editor_text(ed);
		const std::string fixed = simplify ? typography::simplify_text(text, _s.markdown) : typography::fix_text(text, _s.markdown);
		if (fixed == text)
		{
			status(TR("MSG_TYPO_NOTHING"));
			return;
		}
		const int last = ImGuiProse::GetLineCount(ed);
		int len = 0;
		ImGuiProse::GetLine(ed, last, &len);
		ImGuiProse::Replace(ed, ImGuiProsePos(1, 0), ImGuiProsePos(last, len), fixed.c_str());
		ImGuiProse::SetCaret(ed, caret, false);
		status(TR(simplify ? "MSG_TYPO_SIMPLIFIED" : "MSG_TYPO_FIXED"));
	}
	else
	{
		int len = 0;
		const char* s = ImGuiProse::GetLine(ed, caret.Line, &len);
		const std::string line(s, len), fixed = simplify ? typography::simplify_line(line, _s.markdown) : typography::fix_line(line, _s.markdown);
		if (fixed != line)
		{
			ImGuiProse::Replace(ed, ImGuiProsePos(caret.Line, 0), ImGuiProsePos(caret.Line, len), fixed.c_str());
			ImGuiProse::SetCaret(ed, ImGuiProsePos(caret.Line, std::min(caret.Column, (int)fixed.size())), false);
		}
	}
}

// Inserts text at the caret of the destination (character table, scripts), replacing the selection
void App::insert_text(const std::string& s)
{
	ImGuiProseEditor* ed = _dst.editor;
	ImGuiProsePos a, b;
	if (ImGuiProse::GetSelection(ed, &a, &b))
		ImGuiProse::Replace(ed, a, b, s.c_str());
	else
		ImGuiProse::Replace(ed, ImGuiProse::GetCaret(ed), ImGuiProse::GetCaret(ed), s.c_str());
}

//-----------------------------------------------------------------------------
// Navigation, search, table of contents
//-----------------------------------------------------------------------------

// Moves the caret of the active pane to a line (kind 0) or to a paragraph (kind 1) and scrolls there
void App::go_to(int kind, int value)
{
	ImGuiProseEditor* ed = _active->editor;
	int line = value;
	if (kind == 1)
		line = ImGuiProse::GetLineOfParagraph(ed, std::max(1, std::min(value, ImGuiProse::GetParagraphCount(ed))));
	line = std::max(1, std::min(line, ImGuiProse::GetLineCount(ed)));
	ImGuiProse::SetCaret(ed, ImGuiProsePos(line, 0));
	ImGuiProse::ScrollToLine(ed, line);
}

// Moves the caret to the previous or next paragraph
void App::move_paragraph(int delta)
{
	ImGuiProseEditor* ed = _active->editor;
	int line = ImGuiProse::GetCaret(ed).Line;
	const int count = ImGuiProse::GetLineCount(ed);
	for (line += delta; line >= 1 && line <= count; line += delta)
		if (ImGuiProse::GetParagraphOfLine(ed, line) > 0)
		{
			ImGuiProse::SetCaret(ed, ImGuiProsePos(line, 0));
			return;
		}
}

// Moves to the previous or next paragraph which differs from the source
void App::jump_diff(int dir)
{
	if (_diff.dst_marks.empty())
		return;
	std::vector<int> paras;
	for (const diff::Mark& m : _diff.dst_marks)
		paras.push_back(m.para + 1);
	std::sort(paras.begin(), paras.end());
	paras.erase(std::unique(paras.begin(), paras.end()), paras.end());
	const int cur = ImGuiProse::GetParagraphOfLine(_dst.editor, ImGuiProse::GetCaret(_dst.editor).Line);
	int target = 0;
	if (dir > 0)
	{
		auto it = std::upper_bound(paras.begin(), paras.end(), cur);
		target = it == paras.end() ? paras.front() : *it;
	}
	else
	{
		auto it = std::lower_bound(paras.begin(), paras.end(), cur);
		target = it == paras.begin() ? paras.back() : *(it - 1);
	}
	const int line = ImGuiProse::GetLineOfParagraph(_dst.editor, target);
	if (line > 0)
	{
		ImGuiProse::SetCaret(_dst.editor, ImGuiProsePos(line, 0));
		ImGuiProse::ScrollToLine(_dst.editor, line);
	}
}

// Lower case of the ASCII letters only (enough for the file extensions)
static std::string lower_ascii(std::string s)
{
	for (char& c : s)
		if (c >= 'A' && c <= 'Z')
			c = (char)(c + 32);
	return s;
}

// Position (line, byte column) of a byte offset of the text of an editor (lines joined by \n)
static void position_of(const std::vector<int>& line_starts, int offset, int* line, int* column)
{
	const int n = (int)(std::upper_bound(line_starts.begin(), line_starts.end(), offset) - line_starts.begin());
	*line = std::max(1, n);
	*column = offset - line_starts[*line - 1];
}

// Offset of the first byte of each line of a text
static std::vector<int> starts_of_lines(const std::string& text)
{
	std::vector<int> starts(1, 0);
	for (size_t i = 0; i < text.size(); i++)
		if (text[i] == '\n')
			starts.push_back((int)i + 1);
	return starts;
}

// The search engine with the options of the find box. False if the expression is wrong (the error is shown in the box).
bool App::prepare_search()
{
	search::Options o;
	o.regex = _find_regex;
	o.match_case = _find_case;
	o.whole_word = _find_word;
	_engine.set(_find_text, o);
	_find_error = _engine.error();
	return _find_error.empty() && !_engine.empty();
}

// Finds the matches of the find box in the active editor, for the highlights and the counter
void App::update_matches()
{
	_matches.clear();
	if (!prepare_search())
		return;
	const std::string text = editor_text(_active->editor);
	const std::vector<int> starts = starts_of_lines(text);
	std::vector<search::Match> found;
	_engine.find_all(text, found, 5000);
	for (const search::Match& m : found)
	{
		FindMatch f;
		position_of(starts, m.start, &f.line, &f.column);
		position_of(starts, m.end, &f.end_line, &f.end_column);
		_matches.push_back(f);
	}
}

// Selects a match in the active editor and scrolls to it
void App::select_match(const FindMatch& m)
{
	ImGuiProse::SetSelection(_active->editor, ImGuiProsePos(m.line, m.column), ImGuiProsePos(m.end_line, m.end_column));
	ImGuiProse::SetCaret(_active->editor, ImGuiProsePos(m.end_line, m.end_column));
	ImGuiProse::ScrollToLine(_active->editor, m.line);
}

// Goes to the next (dir > 0) or previous match, from the caret, wrapping around
void App::find_next(int dir)
{
	update_matches();
	if (_matches.empty())
		return;
	const ImGuiProsePos caret = ImGuiProse::GetCaret(_active->editor);
	int pick = -1;
	if (dir > 0)
	{
		for (size_t i = 0; i < _matches.size(); i++)
			if (_matches[i].line > caret.Line || (_matches[i].line == caret.Line && _matches[i].column >= caret.Column))
			{
				ImGuiProsePos a, b;
				if (ImGuiProse::GetSelection(_active->editor, &a, &b) && _matches[i].line == a.Line && _matches[i].column == a.Column)
					continue;
				pick = (int)i;
				break;
			}
		if (pick < 0)
			pick = 0;
	}
	else
	{
		for (size_t i = _matches.size(); i-- > 0;)
			if (_matches[i].line < caret.Line || (_matches[i].line == caret.Line && _matches[i].column < caret.Column))
			{
				pick = (int)i;
				break;
			}
		if (pick < 0)
			pick = (int)_matches.size() - 1;
	}
	select_match(_matches[pick]);
}

// Searches every chapter of the project (destination, else source) and fills the list of hits
void App::search_all()
{
	_hits.clear();
	_hits_for = _find_text;
	if (!_has_project || !prepare_search())
		return;
	for (int i = 0; i < (int)_project.docs.size() && _hits.size() < 2000; i++)
	{
		std::string text;
		if (i == _cur)
			text = editor_text(_dst.editor);
		else if (!(util::exists(_project.docs[i].dst_path) && util::read_text(_project.docs[i].dst_path, text)))
			util::read_text(_project.docs[i].src_path, text);
		const std::vector<int> starts = starts_of_lines(text);
		std::vector<search::Match> found;
		_engine.find_all(text, found, 2000);
		int last_line = 0;
		for (const search::Match& m : found)
		{
			int line, column;
			position_of(starts, m.start, &line, &column);
			if (line == last_line)
				continue;
			last_line = line;
			const int end = line < (int)starts.size() ? starts[line] - 1 : (int)text.size();
			_hits.push_back({ i, line, text.substr((size_t)starts[line - 1], (size_t)std::max(0, end - starts[line - 1])) });
			if (_hits.size() >= 2000)
				break;
		}
	}
}

// The matches are replaced in the destination, in one undoable step
void App::replace_in_editor(bool all)
{
	if (!prepare_search() || _active != &_dst)
		return;
	const std::string repl = _replace_text;
	ImGuiProseEditor* ed = _dst.editor;
	const std::string text = editor_text(ed);
	const std::vector<int> starts = starts_of_lines(text);
	std::vector<search::Match> found;
	_engine.find_all(text, found, (size_t)-1 / 4, &repl);
	if (found.empty())
	{
		status(TR("MSG_FIND_NOTHING"));
		return;
	}
	if (!all)
	{
		// The match which is selected, else the next one from the caret
		const ImGuiProsePos caret = ImGuiProse::GetCaret(ed);
		ImGuiProsePos a, b;
		const bool selected = ImGuiProse::GetSelection(ed, &a, &b);
		const search::Match* pick = nullptr;
		for (const search::Match& m : found)
		{
			int line, column;
			position_of(starts, m.start, &line, &column);
			if (selected ? (line == a.Line && column == a.Column) : (line > caret.Line || (line == caret.Line && column >= caret.Column)))
			{
				pick = &m;
				break;
			}
		}
		if (!pick)
		{
			find_next(1);										// nothing selected which matches: go to the next match
			return;
		}
		int l1, c1, l2, c2;
		position_of(starts, pick->start, &l1, &c1);
		position_of(starts, pick->end, &l2, &c2);
		ImGuiProse::Replace(ed, ImGuiProsePos(l1, c1), ImGuiProsePos(l2, c2), pick->replacement.c_str());
		if (Doc* d = current_doc())
			d->dirty = true;
		update_matches();
		find_next(1);
		return;
	}
	int count = 0;
	const std::string result = _engine.replace_all(text, repl, count);
	const ImGuiProsePos caret = ImGuiProse::GetCaret(ed);
	const int last = ImGuiProse::GetLineCount(ed);
	int len = 0;
	ImGuiProse::GetLine(ed, last, &len);
	ImGuiProse::Replace(ed, ImGuiProsePos(1, 0), ImGuiProsePos(last, len), result.c_str());
	ImGuiProse::SetCaret(ed, ImGuiProsePos(std::min(caret.Line, ImGuiProse::GetLineCount(ed)), 0), false);
	if (Doc* d = current_doc())
		d->dirty = true;
	status(i18n::fmt(TR("MSG_FIND_REPLACED"), count));
	update_matches();
}

// Every chapter of the project: the files of the destination are rewritten (a version is kept in the history)
void App::replace_in_project()
{
	if (!_has_project || !prepare_search())
		return;
	const std::string repl = _replace_text;
	int total = 0, files = 0;
	for (int i = 0; i < (int)_project.docs.size(); i++)
	{
		if (i == _cur)
		{
			const std::string before = editor_text(_dst.editor);
			int count = 0;
			const std::string result = _engine.replace_all(before, repl, count);
			if (count > 0)
			{
				const int last = ImGuiProse::GetLineCount(_dst.editor);
				int len = 0;
				ImGuiProse::GetLine(_dst.editor, last, &len);
				ImGuiProse::Replace(_dst.editor, ImGuiProsePos(1, 0), ImGuiProsePos(last, len), result.c_str());
				if (Doc* d = current_doc())
					d->dirty = true;
				total += count;
				files++;
			}
			continue;
		}
		Doc& d = _project.docs[i];
		std::string text;
		if (!(util::exists(d.dst_path) && util::read_text(d.dst_path, text)))
			util::read_text(d.src_path, text);
		int count = 0;
		const std::string result = _engine.replace_all(text, repl, count);
		if (count > 0 && util::write_text(d.dst_path, result, d.crlf))
		{
			History::add(d.dst_path, result, "replace");
			total += count;
			files++;
		}
	}
	status(i18n::fmt(TR("MSG_FIND_REPLACED_PROJECT"), total, files));
	update_matches();
}

// Builds the table of contents text (headings, with the chapters when the project has several)
void App::generate_toc()
{
	if (!_has_project)
		return;
	refresh_headings();
	std::vector<toc::Chapter> chapters;
	for (const Doc& d : _project.docs)
		if (!d.annex)
			chapters.push_back({ d.rel, d.headings });
	_toc_multi = _project.is_folder && chapters.size() > 1;
	_toc_text = toc::generate(chapters, _s.markdown, _toc_multi);
	_show_toc = true;
}

//-----------------------------------------------------------------------------
// Theme, spans
//-----------------------------------------------------------------------------

// Light or dark theme, accent colour, and the colours of the editors
void App::apply_theme()
{
	if (_s.dark)
		ImGui::StyleColorsDark();
	else
		ImGui::StyleColorsLight();
	ImGuiStyle& st = ImGui::GetStyle();
	st.WindowRounding = 4.0f;
	st.FrameRounding = 4.0f;
	st.PopupRounding = 4.0f;
	st.ScrollbarRounding = 6.0f;
	st.GrabRounding = 4.0f;
	st.TabRounding = 4.0f;
	st.FramePadding = ImVec2(8.0f, 4.0f);
	st.ItemSpacing = ImVec2(8.0f, 5.0f);
	st.ScrollbarSize = 14.0f;
	if (_s.dark && _s.grey)
	{
		// Between the two: the backgrounds of the interface are lifted to a grey
		static const ImGuiCol backgrounds[] = { ImGuiCol_WindowBg, ImGuiCol_ChildBg, ImGuiCol_PopupBg, ImGuiCol_MenuBarBg, ImGuiCol_TitleBg, ImGuiCol_TitleBgActive, ImGuiCol_TitleBgCollapsed,
			ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_ScrollbarBg, ImGuiCol_TableHeaderBg, ImGuiCol_TableRowBgAlt };
		for (ImGuiCol col : backgrounds)
		{
			ImVec4& c = st.Colors[col];
			c.x = std::min(1.0f, c.x + 0.17f);
			c.y = std::min(1.0f, c.y + 0.17f);
			c.z = std::min(1.0f, c.z + 0.17f);
		}
	}
	_applied_dark = _s.dark;
	_applied_grey = _s.grey;
	_theme_set = true;
}

// Light, grey (between the two) or dark
void App::set_theme(int theme)
{
	_s.dark = theme != 0;
	_s.grey = theme == 1;
	_s.save();
}

// Rebuilds every decoration of the editors: differences with the source, spelling and grammar squiggles,
// style marks, search matches, notes and the paragraph which is current
void App::rebuild_spans()
{
	locate_notes();
	const bool dark = _s.dark;
	// Colours of the differences: paragraph changed, added, removed, then the words added and removed. Dark and light themes, by set
	static const ImU32 sets[5][2][5] = {
		{ { IM_COL32(110, 90, 25, 90), IM_COL32(30, 90, 50, 110), IM_COL32(120, 40, 40, 110), IM_COL32(50, 140, 80, 150), IM_COL32(170, 60, 60, 150) },
		  { IM_COL32(255, 235, 160, 150), IM_COL32(200, 240, 205, 170), IM_COL32(250, 205, 205, 170), IM_COL32(140, 220, 155, 200), IM_COL32(240, 150, 150, 200) } },
		// Strong: faint paragraphs, words in solid colours which keep the text readable
		{ { IM_COL32(120, 100, 30, 45), IM_COL32(40, 120, 60, 45), IM_COL32(150, 50, 50, 45), IM_COL32(0, 105, 45, 255), IM_COL32(150, 30, 30, 255) },
		  { IM_COL32(255, 240, 180, 110), IM_COL32(205, 242, 210, 110), IM_COL32(250, 210, 210, 110), IM_COL32(110, 205, 135, 255), IM_COL32(238, 120, 120, 255) } },
		// Blue and orange, for the colour blind
		{ { IM_COL32(110, 110, 110, 60), IM_COL32(40, 90, 170, 70), IM_COL32(190, 105, 20, 70), IM_COL32(30, 95, 190, 255), IM_COL32(190, 100, 10, 255) },
		  { IM_COL32(215, 215, 215, 140), IM_COL32(190, 215, 250, 150), IM_COL32(252, 220, 180, 150), IM_COL32(110, 160, 245, 255), IM_COL32(245, 160, 70, 255) } },
		// Discreet
		{ { IM_COL32(110, 90, 25, 35), IM_COL32(30, 90, 50, 40), IM_COL32(120, 40, 40, 40), IM_COL32(50, 140, 80, 90), IM_COL32(170, 60, 60, 90) },
		  { IM_COL32(255, 235, 160, 70), IM_COL32(200, 240, 205, 80), IM_COL32(250, 205, 205, 80), IM_COL32(140, 220, 155, 130), IM_COL32(240, 150, 150, 130) } },
		// Grey: the words on a grey background, between the default and the strong colours
		{ { IM_COL32(110, 100, 60, 65), IM_COL32(50, 100, 70, 70), IM_COL32(130, 60, 60, 70), IM_COL32(100, 100, 100, 200), IM_COL32(100, 100, 100, 200) },
		  { IM_COL32(255, 238, 175, 130), IM_COL32(205, 238, 210, 140), IM_COL32(248, 210, 210, 140), IM_COL32(195, 195, 195, 220), IM_COL32(195, 195, 195, 220) } },
	};
	const ImU32* set = sets[std::max(0, std::min(4, _s.diff_colors))][dark ? 0 : 1];
	const ImU32 changed = set[0], added = set[1], removed = set[2], word_added = set[3], word_removed = set[4];

	auto build = [&](Pane& pane, const std::vector<diff::Mark>& marks, const std::vector<diff::Word>& words)
	{
		std::vector<ImGuiProseSpan> spans;
		if (_s.show_diff)
		{
			for (const diff::Mark& m : marks)
			{
				const int line = ImGuiProse::GetLineOfParagraph(pane.editor, m.para + 1);
				if (line > 0)
					spans.push_back(ImGuiProseSpan(line, -1, -1, m.kind == diff::Added ? added : (m.kind == diff::Removed ? removed : changed)));
			}
			for (const diff::Word& w : words)
			{
				const int line = ImGuiProse::GetLineOfParagraph(pane.editor, w.para + 1);
				if (line > 0)
					spans.push_back(ImGuiProseSpan(line, w.start, w.start + w.length, w.kind == diff::WordAdded ? word_added : word_removed));
			}
		}
		// Notes: the paragraphs which have one
		if (!pane.is_source)
		{
			std::vector<int> marks;
			for (const auto& np : _note_paras)
				marks.push_back(ImGuiProse::GetLineOfParagraph(pane.editor, np.first));
			ImGuiProse::SetGutterMarks(pane.editor, marks.data(), (int)marks.size());
		}
		if (!pane.is_source)
			for (const auto& np : _note_paras)
			{
				const int line = ImGuiProse::GetLineOfParagraph(pane.editor, np.first);
				if (line > 0)
					spans.push_back(ImGuiProseSpan(line, -1, -1, dark ? IM_COL32(150, 90, 200, 60) : IM_COL32(200, 160, 235, 110)));
			}
		// Style analysis: the passages are colored by kind, stronger when the kind weighs more in the indication
		if (_show_style && _style_done && _style_highlight && &pane == &style_pane())
			for (const StyleMark& mk : _style_marks)
			{
				if (mk.doc >= 0 && mk.doc != _cur)
					continue;
				static const unsigned char rgb[][3] = { { 70, 130, 230 }, { 230, 70, 70 }, { 235, 150, 50 }, { 165, 90, 220 }, { 40, 180, 170 }, { 225, 200, 50 }, { 150, 150, 150 }, { 230, 100, 170 }, { 240, 90, 60 }, { 120, 200, 90 }, { 90, 90, 230 } };
				const style::Observation& o = _style_report.observations[mk.obs];
				const style::Contribution* c = style_points(o.kind);
				const double w = c && c->max_points > 0.0 ? c->points / c->max_points : 0.3;
				const int alpha = (int)((dark ? 70 : 90) + 130 * w);
				const unsigned char* k = rgb[std::min<size_t>(o.kind, 10)];
				spans.push_back(ImGuiProseSpan(mk.line, mk.start, mk.end, IM_COL32(k[0], k[1], k[2], alpha)));
			}
		// Spelling: wavy underlines under the words the dictionary does not know (not in code blocks)
		if (_s.spell_check && _spell.available())
		{
			const int lines = ImGuiProse::GetLineCount(pane.editor);
			bool fence = false;
			std::vector<std::pair<int, int>> errors;
			for (int i = 1; i <= lines; i++)
			{
				int len = 0;
				const char* s = ImGuiProse::GetLine(pane.editor, i, &len);
				if (_s.markdown)
				{
					int a = 0;
					while (a < len && (s[a] == ' ' || s[a] == '\t')) a++;
					if (len - a >= 3 && (strncmp(s + a, "```", 3) == 0 || strncmp(s + a, "~~~", 3) == 0))
					{
						fence = !fence;
						continue;
					}
				}
				if (fence)
					continue;
				_spell.find_errors(s, len, _s.markdown, errors);
				for (const auto& e : errors)
					spans.push_back(ImGuiProseSpan(i, e.first, e.second, IM_COL32(230, 60, 60, 255), ImGuiProseSpanKind_Squiggle));
			}
		}
		// Grammar: blue wavy underlines (the destination only)
		if (_s.grammar_check && !pane.is_source)
		{
			const int lines = ImGuiProse::GetLineCount(pane.editor);
			bool fence = false;
			for (int i = 1; i <= lines; i++)
			{
				int len = 0;
				const char* s = ImGuiProse::GetLine(pane.editor, i, &len);
				if (_s.markdown)
				{
					int a = 0;
					while (a < len && (s[a] == ' ' || s[a] == '\t')) a++;
					if (len - a >= 3 && (strncmp(s + a, "```", 3) == 0 || strncmp(s + a, "~~~", 3) == 0))
					{
						fence = !fence;
						continue;
					}
					if (a < len && s[a] == '#')
						continue;
				}
				if (fence)
					continue;
				for (const grammar::Issue& is : grammar_issues(std::string(s, (size_t)len)))
					spans.push_back(ImGuiProseSpan(i, is.start, is.end, IM_COL32(60, 140, 240, 255), ImGuiProseSpanKind_Squiggle));
			}
		}
		if (_show_find && _active == &pane)
			for (const FindMatch& m : _matches)
				for (int l = m.line; l <= m.end_line; l++)
					spans.push_back(ImGuiProseSpan(l, l == m.line ? m.column : 0, l == m.end_line ? m.end_column : -1, dark ? IM_COL32(90, 130, 220, 140) : IM_COL32(120, 170, 255, 150)));
		ImGuiProse::SetSpans(pane.editor, spans.data(), (int)spans.size());
	};
	build(_src, _diff.src_marks, _diff.src_words);
	build(_dst, _diff.dst_marks, _diff.dst_words);
}

//-----------------------------------------------------------------------------
// Test bridge commands
//-----------------------------------------------------------------------------

// Commands of the test bridge, specific to the application (open, goto, find, script, grammar...). False if unknown.
bool App::command(const std::vector<std::string>& a)
{
	if (a.empty())
		return false;
	const std::string& c = a[0];
	if (c == "open" && a.size() > 1) return open_file_path(a[1], a.size() > 2 ? a[2] : "");
	if (c == "openfolder" && a.size() > 1) return open_folder_path(a[1], a.size() > 2 ? a[2] : "");
	if (c == "save") return save();
	if (c == "lang" && a.size() > 1) { i18n::load(a[1]); return true; }
	if (c == "excluded") { _show_excluded = true; return true; }
	if (c == "setoriginal" && a.size() > 1) { set_original(std::atoi(a[1].c_str())); return true; }
	if (c == "newfile" && a.size() > 1) { create_file(a[1]); return true; }
	if (c == "undo") { ImGuiProse::Undo(_dst.editor); return true; }
	if (c == "caret" && a.size() > 2) { ImGuiProse::SetCaret(_dst.editor, ImGuiProsePos(std::atoi(a[1].c_str()), std::atoi(a[2].c_str())), false); return true; }
	if (c == "sel" && a.size() > 4) { ImGuiProse::SetSelection(_dst.editor, ImGuiProsePos(std::atoi(a[1].c_str()), std::atoi(a[2].c_str())), ImGuiProsePos(std::atoi(a[3].c_str()), std::atoi(a[4].c_str()))); return true; }
	if (c == "md" && a.size() > 1)
	{
		const std::string& k = a[1];
		if (k == "bold") md_wrap("**", "**");
		else if (k == "italic") md_wrap("*", "*");
		else if (k == "strike") md_wrap("~~", "~~");
		else if (k == "code") md_wrap("`", "`");
		else if (k == "h0") md_lines(1, 0);
		else if (k == "h1") md_lines(1, 1);
		else if (k == "h2") md_lines(1, 2);
		else if (k == "h3") md_lines(1, 3);
		else if (k == "bullet") md_lines(2, 0);
		else if (k == "numbered") md_lines(3, 0);
		else if (k == "quote") md_lines(4, 0);
		else if (k == "task") md_lines(5, 0);
		else if (k == "link") md_link();
		else if (k == "codeblock") md_code_block();
		else if (k == "rule") md_rule();
		return true;
	}
	if (c == "confirm") { _yesno_accept = true; return true; }
	if (c == "deletedata") { delete_project_data(); return true; }
	if (c == "exportdata" && a.size() > 1) { std::string error; if (_has_project && _project.export_data(a[1], error)) status(a[1]); else status(error); return true; }
	if (c == "importdata" && a.size() > 1) { import_project_data(a[1]); return true; }
	if (c == "refresh") { refresh_project(); return true; }
	if (c == "reorder" && a.size() > 2) { reorder_doc(std::atoi(a[1].c_str()), std::atoi(a[2].c_str())); return true; }
	if (c == "exclude" && a.size() > 1) { exclude_doc(std::atoi(a[1].c_str())); return true; }
	if (c == "include" && a.size() > 1) { include_doc(a[1]); return true; }
	if (c == "doc" && a.size() > 1) { request_open_doc(std::atoi(a[1].c_str())); return true; }
	if (c == "untypo") { fix_typography(a.size() > 1 && a[1] == "all", true); return true; }
	if (c == "typo") { fix_typography(a.size() > 1 && a[1] == "all"); return true; }
	if (c == "toc") { generate_toc(); return true; }
	if (c == "theme" && a.size() > 1) { set_theme(a[1] == "dark" ? 2 : a[1] == "grey" ? 1 : 0); return true; }
	if (c == "reading" && a.size() > 1) { set_reading(a[1] == "on"); return true; }
	if (c == "savestate") { save_state(); return true; }
	if (c == "font" && a.size() > 2) { (a[1] == "ui" ? _s.ui_font : a[1] == "mono" ? _s.mono_font : _s.editor_font) = a[2]; return true; }
	if (c == "stats") { update_stats(); _show_stats = true; return true; }
	if (c == "spell" && a.size() > 1) { _s.spell_check = a[1] == "on"; rebuild_spans(); return true; }
	if (c == "plang" && a.size() > 1) { set_project_language(a[1]); return true; }
	if (c == "langs") { for (const auto& l : i18n::languages()) printf("%s = %s\n", l.first.c_str(), l.second.c_str()); return true; }
	if (c == "script" && a.size() > 1)
	{
		// script <name>: starts the script (the dialog box, if it has one, stays open)
		for (const pyscript::Info& s : pyscript::list(i18n::current()))
			if (s.name == a[1])
			{
				start_script(s.path);
				return true;
			}
		printf("script not found: %s\n", a[1].c_str());
		return true;
	}
	// findopts <regex 0|1> <case 0|1> <word 0|1> <find> [replace]; replace one | all | project
	if (c == "findopts" && a.size() > 4)
	{
		_find_regex = a[1] == "1"; _find_case = a[2] == "1"; _find_word = a[3] == "1";
		snprintf(_find_text, sizeof(_find_text), "%s", a[4].c_str());
		snprintf(_replace_text, sizeof(_replace_text), "%s", a.size() > 5 ? a[5].c_str() : "");
		_show_find = true;
		_active = &_dst;
		update_matches();
		printf("matches=%d error=%s\n", (int)_matches.size(), _find_error.c_str());
		return true;
	}
	if (c == "replace" && a.size() > 1) { if (a[1] == "project") replace_in_project(); else replace_in_editor(a[1] == "all"); return true; }
	if (c == "anchors") { const auto s = ImGuiProse::GetScrollAnchor(_src.editor), d = ImGuiProse::GetScrollAnchor(_dst.editor); printf("src %d %.3f %.3f  dst %d %.3f %.3f settle=%d\n", s.Paragraph, s.Fraction, ImGuiProse::GetScrollFraction(_src.editor), d.Paragraph, d.Fraction, ImGuiProse::GetScrollFraction(_dst.editor), _sync_settle); return true; }
	if (c == "vcs") { _show_vcs = true; vcs_refresh(); return true; }
	if (c == "vcscommit" && a.size() > 1) { std::string out; if (dirty()) save(); const bool ok = vcs::commit(_vcs, _project.source_root, a[1], out, _s.vcs_include_data); vcs_refresh(); printf("commit %d: %s\n", (int)ok, out.c_str()); return true; }
	if (c == "names") { _show_names = true; return true; }
	if (c == "note" && a.size() > 1) { add_note_here(); snprintf(_note_text, sizeof(_note_text), "%s", a[1].c_str()); const Doc* d = current_doc(); const auto paras = paragraphs(_dst.editor); if (d && _note_target_para >= 1 && _note_target_para <= (int)paras.size()) { _open_note = false; _notes.push_back({ d->rel, paras[(size_t)_note_target_para - 1].substr(0, 30), _note_target_para, a[1] }); save_notes(); rebuild_spans(); } return true; }
	if (c == "shownotes") { _show_notes = true; return true; }
	if (c == "grammar" && a.size() > 1) { for (const grammar::Issue& is : grammar_issues(a[1])) printf("%s [%d,%d] %s -> %s\n", is.rule.c_str(), is.start, is.end, a[1].substr((size_t)is.start, (size_t)(is.end - is.start)).c_str(), is.suggestions.empty() ? "" : is.suggestions[0].c_str()); return true; }
	if (c == "grammarfile" && a.size() > 1)
	{
		// every paragraph of a file: the number of issues by rule, then a sample with its context
		std::string text;
		util::read_text(a[1], text);
		std::map<std::string, int> counts;
		int shown = 0, paragraphs = 0;
		const int limit = a.size() > 2 ? std::atoi(a[2].c_str()) : 40;
		for (const std::string& line : util::split_lines(text))
		{
			if (line.find_first_not_of(" \t") == std::string::npos)
				continue;
			paragraphs++;
			for (const grammar::Issue& is : grammar_issues(line))
			{
				counts[is.rule]++;
				if (shown++ < limit)
				{
					const int from = std::max(0, is.start - 25);
					printf("%-18s %s [[%s]] %s  -> %s\n", is.rule.c_str(), line.substr((size_t)from, (size_t)(is.start - from)).c_str(), line.substr((size_t)is.start, (size_t)(is.end - is.start)).c_str(), line.substr((size_t)is.end, 20).c_str(), is.suggestions.empty() ? "" : is.suggestions[0].c_str());
				}
			}
		}
		printf("paragraphs=%d\n", paragraphs);
		for (const auto& kv : counts)
			printf("%-20s %d\n", kv.first.c_str(), kv.second);
		return true;
	}
	if (c == "problems") { _show_problems = true; return true; }
	if (c == "charmap") { _show_charmap = true; return true; }
	if (c == "about") { _open_about = true; return true; }
	if (c == "export") { _open_export = true; return true; }
	if (c == "scriptok") { if (_script_active) _script_ok = true; return true; }
	if (c == "scripteditor") { _show_script_editor = true; return true; }
	if (c == "style") { _show_style = true; run_style(); const auto& m = _style_report.metrics; printf("words=%d sentences=%d mean=%.1f cv=%.2f lex=%.2f conn=%.1f stock=%.1f long=%d enum=%d obs=%d\n", m.words, m.sentences, m.mean_sentence, m.sentence_variation, m.lexical_diversity, m.connectors_per_1000, m.stock_phrases_per_1000, m.long_sentences, m.enumerations, (int)_style_report.observations.size()); for (const auto& o : _style_report.observations) printf("  kind=%d count=%d text=%s\n", o.kind, o.count, o.text.c_str()); _show_style = true; return true; }
	if (c == "stylehl" && a.size() > 1) { _style_highlight = a[1] == "on"; rebuild_spans(); return true; }
	if (c == "prefs") { _open_prefs = true; return true; }
	if (c == "sysopen" && a.size() > 1) return open_from_system(a[1]);
	if (c == "sysmode" && a.size() > 1) { _s.system_open_mode = std::atoi(a[1].c_str()); return true; }
	if (c == "tree" && a.size() > 1) { _s.show_tree = a[1] == "on"; return true; }
	if (c == "preview" && a.size() > 2) { (a[1] == "src" ? _src : _dst).preview = a[2] == "on"; return true; }
	if (c == "goto" && a.size() > 1) { go_to(a.size() > 2 && a[2] == "p" ? 1 : 0, std::atoi(a[1].c_str())); return true; }
	if (c == "find" && a.size() > 1) { snprintf(_find_text, sizeof(_find_text), "%s", a[1].c_str()); _show_find = true; find_next(1); return true; }
	if (c == "tag" && a.size() > 1) { add_tag(a[1]); return true; }
	if (c == "tagview" && a.size() > 1) { show_tag(std::atoi(a[1].c_str())); return true; }
	if (c == "tagoriginal") { use_tag_as_original(); _yesno_accept = true; return true; }
	if (c == "newversion" && a.size() > 1) { _new_version = a[1]; return true; }
	if (c == "welcome") { _s.welcome_pending = true; return true; }
	if (c == "checkupdates") { _update.start(); return true; }
	if (c == "history") { if (Doc* d = current_doc()) { _snapshots = history_list(d->dst_path); _snapshot_selected = -1; _show_history = true; if (a.size() > 1 && std::atoi(a[1].c_str()) < (int)_snapshots.size()) { _snapshot_selected = std::atoi(a[1].c_str()); _snapshot_diff = diff::lines(History::read(_snapshots[(size_t)_snapshot_selected]), editor_text(_dst.editor), _snapshot_only_changes); } } return true; }
	if (c == "set" && a.size() > 2)
	{
		const bool on = a[2] == "on";
		if (a[1] == "wrap") _s.wrap = on; else if (a[1] == "diff") _s.show_diff = on; else if (a[1] == "sync") _s.sync_scroll = on;
		else if (a[1] == "nbsp") _s.show_nbsp = on; else if (a[1] == "invisible") _s.show_invisible = on; else if (a[1] == "lines") _s.line_numbers = on; else if (a[1] == "paras") _s.paragraph_numbers = on;
		else if (a[1] == "autotypo") _s.auto_typography = on; else if (a[1] == "mono") _s.mono_editor = on; else if (a[1] == "markdown") _s.markdown = on;
		else if (a[1] == "log") _s.show_log = on;
		else if (a[1] == "fontsize") _s.font_size = (float)std::atof(a[2].c_str());
		return true;
	}
	if (c == "status")
	{
		Doc* d = current_doc();
		const ImGuiProsePos p = ImGuiProse::GetCaret(_dst.editor);
		printf("font=%.0f ui=%.0f ",_s.font_size,_s.ui_font_size); printf("doc=%d dirty=%d paras=%d/%d caret=%d:%d diff=+%d ~%d -%d headings=%d\n", _cur, d ? d->dirty : 0, ImGuiProse::GetParagraphCount(_src.editor),
			ImGuiProse::GetParagraphCount(_dst.editor), p.Line, p.Column, _diff.added, _diff.changed, _diff.removed, (int)_headings.size());
		return true;
	}
	if (c == "dump" && a.size() > 1)
	{
		util::write_text(a[1], editor_text(_dst.editor));
		return true;
	}
	return false;
}

// A file given by the system (double click, Open with): reading mode, preview or editing, according to the preferences
bool App::open_from_system(const std::string& path)
{
	if (util::is_directory(path))
		return open_folder_path(path);
	if (!open_file_path(path))
		return false;
	if (_s.system_open_mode == 2 || !_has_project)
		return true;
	_force_reading = true;
	_src.preview = (_s.system_open_mode == 1) && _s.markdown;
	return true;
}
//-----------------------------------------------------------------------------
// Statistics: words, characters, paragraphs
//-----------------------------------------------------------------------------

// Space characters, including the no-break ones
static bool stat_is_space(unsigned int c)
{
	return c == ' ' || c == '\t' || c == 0xA0 || c == 0x202F || (c >= 0x2000 && c <= 0x200A) || c == 0x3000;
}

// Letters and digits (any script) and the apostrophes inside a word
static bool stat_is_word_char(unsigned int c)
{
	return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7)
		|| (c >= 0x370 && c <= 0x1FFF) || c >= 0x3040;
}

// Words of a piece of a line: tokens between spaces which hold a letter or a digit (so "##", "---" and lone dashes are not words)
static void stat_count(const char* s, int len, TextStats& st, bool& in_token, bool& token_has_word)
{
	for (int i = 0; i < len;)
	{
		unsigned char b = (unsigned char)s[i];
		int n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 1;
		unsigned int c = n == 1 ? b : (b & (0xFF >> (n + 1)));
		for (int k = 1; k < n && i + k < len; k++)
			c = (c << 6) | ((unsigned char)s[i + k] & 0x3F);
		i += n;
		st.chars++;
		if (stat_is_space(c))
		{
			if (in_token && token_has_word)
				st.words++;
			in_token = token_has_word = false;
			continue;
		}
		st.chars_no_space++;
		in_token = true;
		if (stat_is_word_char(c))
			token_has_word = true;
	}
}

// Counts of a whole editor
static TextStats stat_editor(ImGuiProseEditor* ed)
{
	TextStats st;
	st.lines = ImGuiProse::GetLineCount(ed);
	st.paragraphs = ImGuiProse::GetParagraphCount(ed);
	for (int i = 1; i <= st.lines; i++)
	{
		int len = 0;
		const char* s = ImGuiProse::GetLine(ed, i, &len);
		bool in_token = false, has_word = false;
		stat_count(s, len, st, in_token, has_word);
		if (in_token && has_word)
			st.words++;
	}
	return st;
}

// Words of every chapter: the current one from the editor, the others from their files
void App::count_project()
{
	_chapter_words.assign(_project.docs.size(), 0);
	long long total = 0;
	for (int i = 0; i < (int)_project.docs.size(); i++)
	{
		int words = 0;
		if (_project.docs[i].annex)
			continue;
		if (i == _cur)
			words = _stats_dst.words;
		else
		{
			std::string text;
			if (!(util::exists(_project.docs[i].dst_path) && util::read_text(_project.docs[i].dst_path, text)))
				util::read_text(_project.docs[i].src_path, text);
			TextStats st;
			for (const std::string& line : util::split_lines(text))
			{
				bool in_token = false, has_word = false;
				stat_count(line.data(), (int)line.size(), st, in_token, has_word);
				if (in_token && has_word)
					st.words++;
			}
			words = st.words;
		}
		_chapter_words[i] = words;
		total += words;
	}
	_project_words = total;
}

// Objectives are kept apart from the project (goals.ini in the data folder), so the project file stays as it is
static std::string goals_key(const Project& p)
{
	return p.is_folder ? p.source_root : (p.docs.empty() ? p.source_root : p.docs[0].src_path);
}

// Reads the objectives of the project from goals.ini
void App::load_goals()
{
	_goal_chapter = _goal_total = 0;
	std::string text;
	if (!util::read_text(util::combine(util::data_path(), "goals.ini"), text))
		return;
	const std::string key = goals_key(_project) + "=";
	for (const std::string& line : util::split_lines(text))
		if (line.compare(0, key.size(), key) == 0)
			sscanf(line.c_str() + key.size(), "%d|%d", &_goal_chapter, &_goal_total);
}

// Writes the objectives of the project to goals.ini
void App::save_goals()
{
	const std::string path = util::combine(util::data_path(), "goals.ini");
	std::string text, out;
	util::read_text(path, text);
	const std::string key = goals_key(_project) + "=";
	for (const std::string& line : util::split_lines(text))
		if (!line.empty() && line.compare(0, key.size(), key) != 0)
			out += line + "\n";
	if (_goal_chapter > 0 || _goal_total > 0)
		out += key + std::to_string(_goal_chapter) + "|" + std::to_string(_goal_total) + "\n";
	util::write_text(path, out);
}

// Counts of both panes, a moment after the last change
void App::update_stats()
{
	_stats_src = stat_editor(_src.editor);
	_stats_dst = stat_editor(_dst.editor);
	_stats_due = -1.0;
}

// Words of the selection (computed again only when the selection or the text changes)
int App::selection_words()
{
	ImGuiProsePos a, b;
	ImGuiProseEditor* ed = _active->editor;
	if (!ImGuiProse::GetSelection(ed, &a, &b))
	{
		_sel_chars = 0;
		return 0;
	}
	const long long key = ((long long)a.Line * 1000003 + a.Column) * 1000003 + (long long)b.Line * 1009 + b.Column + (long long)ImGuiProse::GetVersion(ed) * 7919 + (_active == &_src ? 1 : 0);
	if (key == _sel_key)
		return _sel_words;
	TextStats st;
	for (int l = a.Line; l <= b.Line; l++)
	{
		int len = 0;
		const char* s = ImGuiProse::GetLine(ed, l, &len);
		const int from = (l == a.Line) ? a.Column : 0, to = (l == b.Line) ? b.Column : len;
		bool in_token = false, has_word = false;
		stat_count(s + from, std::max(0, to - from), st, in_token, has_word);
		if (in_token && has_word)
			st.words++;
	}
	_sel_key = key;
	_sel_words = st.words;
	_sel_chars = st.chars;
	return _sel_words;
}
// Right click on a word of a pane: the menu of the spelling (suggestions, ignore, add to the dictionary)
// The issues of a paragraph: the cache is made again when the language or the ignored rules change
std::vector<grammar::Issue> App::grammar_issues(const std::string& line)
{
	const std::string language = _has_project ? _project.language : "fr";
	// The Python engine (grammar-engine folder) when it can run, else the rules written in C++
	const bool python = pyscript::grammar_available([this](const std::string& w) { return _spell.available() && _spell.check(w); });
	const std::string key = language + "|" + _s.grammar_ignored + "|" + i18n::current() + (python ? "|py" : "");
	if (key != _grammar_key || _grammar_cache.size() > 20000)
	{
		_grammar_key = key;
		_grammar_cache.clear();
		_grammar.set_language(language);
		std::set<std::string> ignored;
		size_t pos = 0;
		while (pos < _s.grammar_ignored.size())
		{
			size_t comma = _s.grammar_ignored.find(',', pos);
			if (comma == std::string::npos)
				comma = _s.grammar_ignored.size();
			ignored.insert(_s.grammar_ignored.substr(pos, comma - pos));
			pos = comma + 1;
		}
		_grammar.set_ignored(ignored);
		if (!_lexicon_fr_tried && language.rfind("fr", 0) == 0)
		{
			_lexicon_fr_tried = true;
			const std::string app = util::application_path();
			for (const std::string& d : { util::combine(app, "lexicon"), util::combine(app, "../lexicon"), util::combine(app, "../../binote-app/lexicon"), util::combine(app, "../binote-app/lexicon") })
				if (util::exists(util::combine(d, "fr.lex")) && _lexicon_fr.load(util::combine(d, "fr.lex")))
				{
					Logger::log("Lexicon: " + util::combine(d, "fr.lex"));
					break;
				}
		}
		_grammar.set_lexicon(language.rfind("fr", 0) == 0 ? &_lexicon_fr : nullptr);
		_grammar.set_dictionary([this](const std::string& w) { return _spell.available() && _spell.check(w); });
	}
	auto it = _grammar_cache.find(line);
	if (it == _grammar_cache.end())
	{
		std::vector<grammar::Issue> issues;
		json::Value root;
		if (python && json::parse(pyscript::grammar_check(language, i18n::current(), _s.grammar_ignored, line), root))
			for (const json::Value& v : root.items)
			{
				grammar::Issue is;
				is.rule = v.str("rule");
				is.start = (int)v.get("start").number;
				is.end = (int)v.get("end").number;
				is.arg = v.str("arg");
				is.message = v.str("message");
				is.confidence = (float)v.get("confidence").number;
				for (const json::Value& s : v.get("suggestions").items)
					is.suggestions.push_back(s.string);
				issues.push_back(is);
			}
		else
			issues = _grammar.check_paragraph(line);
		if (python)
		{
			// The extra spaces are only looked for by the rules written in C++
			for (const grammar::Issue& is : _grammar.check_paragraph(line))
				if (is.rule == "any.spaces" && std::none_of(issues.begin(), issues.end(), [&](const grammar::Issue& o) { return is.start < o.end && o.start < is.end; }))
					issues.push_back(is);
			std::sort(issues.begin(), issues.end(), [](const grammar::Issue& x, const grammar::Issue& y) { return x.start < y.start; });
		}
		it = _grammar_cache.emplace(line, issues).first;
	}
	return it->second;
}

// Context menu at a screen position: grammar issue under the mouse first, else the misspelled word (suggestions, add, ignore)
void App::spell_menu_at(Pane& pane, ImVec2 screen_pos)
{
	ImGuiProsePos pos;
	if (!ImGuiProse::GetPositionFromScreen(pane.editor, screen_pos, &pos))
		return;
	// A grammar issue under the mouse comes first
	if (_s.grammar_check && !pane.is_source)
	{
		int glen = 0;
		const char* gs = ImGuiProse::GetLine(pane.editor, pos.Line, &glen);
		for (const grammar::Issue& is : grammar_issues(std::string(gs, (size_t)glen)))
			if (pos.Column >= is.start && pos.Column <= is.end)
			{
				_active = &pane;
				ImGuiProse::SetCaret(pane.editor, pos, false);
				_gram_issue = is;
				_gram_line = pos.Line;
				_gram_message = !is.message.empty() ? is.message : i18n::fmt(TR(grammar::message_key(is.rule).c_str()), is.arg.c_str());
				_open_grammar_menu = true;
				return;
			}
	}
	if (!_s.spell_check || !_spell.available())
		return;
	_active = &pane;
	int len = 0;
	const char* s = ImGuiProse::GetLine(pane.editor, pos.Line, &len);
	std::vector<std::pair<int, int>> errors;
	_spell.find_errors(s, len, _s.markdown, errors);
	for (const auto& e : errors)
		if (pos.Column >= e.first && pos.Column <= e.second)
		{
			ImGuiProse::SetCaret(pane.editor, pos, false);
			_spell_word.assign(s + e.first, e.second - e.first);
			_spell_line = pos.Line;
			_spell_start = e.first;
			_spell_end = e.second;
			_spell_suggestions = _spell.suggest(_spell_word);
			_open_spell_menu = true;
			return;
		}
}
// Language of the text of the project (dictionary of the spelling, typography); not the language of the interface
void App::set_project_language(const std::string& code)
{
	if (!_has_project)
		return;
	_project.language = code;
	if (_project.is_folder)
		_project.save_config();
	else if (util::Recent* r = _s.find_recent(_project.docs[0].src_path))
		r->language = code;
	_s.save();
	if (!_spell.load(code))
		status(i18n::fmt(TR("MSG_SPELL_MISSING_FOR"), code.c_str()));
	else
		status(i18n::fmt(TR("MSG_PROJECT_LANGUAGE"), code.c_str()));
	rebuild_spans();
}
// Runs the style analysis on the destination (or the source) and prepares the marks of the passages
void App::run_style()
{
	Pane& pane = _style_source ? _src : _dst;
	_style_lines.clear();
	_style_origin.clear();
	if (_style_project && _has_project && _project.is_folder)
		for (int i = 0; i < (int)_project.docs.size(); i++)
		{
			const Doc& d = _project.docs[i];
			if (d.annex)
				continue;
			std::vector<std::string> lines;
			if (i == _cur && (!_style_source || _tag_view < 0))
				lines = editor_lines(pane.editor);
			else
			{
				std::string text;
				if (_style_source || !(util::exists(d.dst_path) && util::read_text(d.dst_path, text)))
					util::read_text(d.src_path, text);
				lines = util::split_lines(text);
			}
			for (int n = 0; n < (int)lines.size(); n++)
			{
				_style_lines.push_back(lines[n]);
				_style_origin.push_back({ i, n + 1 });
			}
			_style_lines.push_back(std::string());			// a chapter never continues the paragraph of the previous one
			_style_origin.push_back({ i, (int)lines.size() });
		}
	else
		_style_lines = editor_lines(pane.editor);
	_style_report = style::analyze(_style_lines, _s.markdown, _has_project ? _project.language : "fr");
	_style_done = true;
	_style_marks.clear();
	for (size_t i = 0; i < _style_report.observations.size(); i++)
		for (const style::Passage& p : _style_report.observations[i].passages)
		{
			const bool whole = !_style_origin.empty();
			_style_marks.push_back({ whole ? _style_origin[p.line - 1].first : -1, whole ? _style_origin[p.line - 1].second : p.line, p.start, p.end, (int)i });
		}
	rebuild_spans();
}

// Score contribution which an observation feeds
const style::Contribution* App::style_points(int kind)
{
	const char* key = kind == style::Connector ? "SCORE_CONNECTORS" : kind == style::StockPhrase ? "SCORE_STOCK_PHRASES" : (kind == style::CloseRepetition || kind == style::RepeatedPhrase) ? "SCORE_REPETITIONS"
		: kind == style::SameOpening ? "SCORE_OPENINGS" : kind == style::RedundantParagraphs ? "SCORE_REDUNDANCY" : kind == style::ConstructionFamily ? "SCORE_CONSTRUCTIONS" : kind == style::ParallelStructure ? "SCORE_PARALLELISM" : nullptr;
	if (key)
		for (const style::Contribution& c : _style_report.score.contributions)
			if (c.key == key)
				return &c;
	return nullptr;
}

// Advice for an observation: what to do, and for known French expressions some alternatives
std::string App::style_advice(const style::Observation& o)
{
	const char* key = o.kind == style::Connector ? "ADVICE_CONNECTOR" : o.kind == style::StockPhrase ? "ADVICE_STOCK_PHRASE" : o.kind == style::CloseRepetition ? "ADVICE_CLOSE_REPETITION"
		: o.kind == style::RepeatedPhrase ? "ADVICE_REPEATED_PHRASE" : o.kind == style::SameOpening ? "ADVICE_SAME_OPENING" : o.kind == style::LongSentence ? "ADVICE_LONG_SENTENCE"
		: o.kind == style::RedundantParagraphs ? "ADVICE_REDUNDANT_PARAGRAPHS" : o.kind == style::ConstructionFamily ? "ADVICE_CONSTRUCTION" : o.kind == style::ParallelStructure ? "ADVICE_PARALLEL_STRUCTURE" : o.kind == style::StyleBreak ? "ADVICE_STYLE_BREAK" : "ADVICE_CONSTRUCTION";
	std::string advice = TR(key);
	if (french() && (o.kind == style::Connector || o.kind == style::StockPhrase))
	{
		static const char* const alternatives[][2] = { { "en effet", "car, puisque, (ou rien)" }, { "de plus", "et, aussi, puis, (ou rien)" }, { "par ailleurs", "d'autre part, sinon, (ou rien)" },
			{ "en outre", "et, aussi" }, { "toutefois", "mais, pourtant" }, { "néanmoins", "mais, pourtant, malgré cela" }, { "cependant", "mais, pourtant" }, { "ainsi", "donc, alors, c'est pourquoi" },
			{ "par conséquent", "donc, alors" }, { "en conséquence", "donc, alors" }, { "dès lors", "alors, depuis" }, { "en définitive", "finalement, au fond" }, { "en résumé", "bref, en deux mots" },
			{ "en conclusion", "pour finir, (ou rien)" }, { "dans ce contexte", "alors, dans ce cas" }, { "à cet égard", "sur ce point" }, { "dans cette optique", "dans ce but, pour cela" },
			{ "il est important de noter", "(dire directement la chose)" }, { "il convient de souligner", "(dire directement la chose)" }, { "force est de constater", "on voit que, on constate que" }, { "cela étant dit", "mais, pourtant" } };
		for (const auto& alt : alternatives)
			if (o.text == alt[0])
			{
				advice += "  " + i18n::fmt(TR("ADVICE_ALTERNATIVES"), alt[1]);
				break;
			}
	}
	return advice;
}

//-----------------------------------------------------------------------------
// Working in place: questions, project data
//-----------------------------------------------------------------------------

// The same text whatever the line breaks
static bool same_text(std::string a, std::string b)
{
	a.erase(std::remove(a.begin(), a.end(), '\r'), a.end());
	b.erase(std::remove(b.begin(), b.end(), '\r'), b.end());
	return a == b;
}

// The chapter is modified when its text differs from the one on disk: after undo has brought everything back, it is not any more
// The editor tells only about what is typed in it: the changes made by the program (Markdown buttons, history, replacements) are seen from
// the version of the text, so that none can be lost when the chapter is left
void App::sync_dirty()
{
	Doc* d = current_doc();
	if (!d)
		return;
	const int version = ImGuiProse::GetVersion(_dst.editor);
	if (version == _dirty_version)
		return;
	_dirty_version = version;
	if (d->dirty)
		_dirty_recheck = ImGui::GetTime() + 0.4;
	else if (!same_text(editor_text(_dst.editor), _saved_dst))
		d->dirty = true;
}

void App::recheck_dirty()
{
	_dirty_recheck = -1.0;
	Doc* d = current_doc();
	if (!d || !d->dirty)
		return;
	if (same_text(editor_text(_dst.editor), _saved_dst))
		d->dirty = false;
}

bool App::check_disk()
{
	Doc* d = current_doc();
	if (!d)
		return false;
	// A file which cannot be read (deleted, locked while it is written) is left for the next look
	std::string original, work;
	const bool original_changed = util::read_text(d->src_path, original) && !same_text(original, _saved_src);
	const bool work_changed = util::exists(d->dst_path) && util::read_text(d->dst_path, work) && !same_text(work, _saved_dst);
	if (!original_changed && !work_changed)
		return false;
	const bool lose = (work_changed && d->dirty) || (original_changed && _src_dirty);
	const std::string& path = work_changed ? d->dst_path : d->src_path;
	ask("DLG_DISK_TITLE", i18n::fmt(TR(lose ? "DLG_DISK_TEXT_LOSE" : "DLG_DISK_TEXT"), path.c_str()), "BTN_RELOAD",
		[this, original_changed, work_changed]() { reload_from_disk(original_changed, work_changed); });
	_yesno_cancel = TR("BTN_KEEP");
	_yesno_cancel_action = [this, original_changed, work_changed, original, work]()
	{
		// The text on screen stays: what is on disk is known now, and the next save replaces it
		Doc* doc = current_doc();
		if (!doc)
			return;
		if (original_changed)
			_saved_src = original;
		if (work_changed)
		{
			_saved_dst = work;
			doc->dirty = !same_text(editor_text(_dst.editor), _saved_dst);
		}
		refresh_modified(doc);
	};
	return true;
}

// Reads again what another program changed; the unsaved text of the work goes to the history first
void App::reload_from_disk(bool original, bool work)
{
	Doc* d = current_doc();
	if (!d)
		return;
	remember_position();
	std::string text;
	if (work && util::read_text(d->dst_path, text))
	{
		if (d->dirty)
			History::add(d->dst_path, editor_text(_dst.editor), "auto");
		ImGuiProse::SetText(_dst.editor, text.c_str());
		_saved_dst = text;
		d->dirty = false;
		_dirty_recheck = -1.0;
		_dirty_version = -1;
		_dst.md_version = -1;
	}
	if (original && util::read_text(d->src_path, text))
	{
		ImGuiProse::SetText(_src.editor, text.c_str());
		_saved_src = text;
		_src_dirty = false;
		_src.md_version = -1;
		load_tags();
	}
	refresh_modified(d);
	refresh_headings();
	_diff_due = ImGui::GetTime();
	_seen_src_version = _seen_dst_version = -1;
	if (const auto at = _positions.find(d->rel); at != _positions.end())
		restore_position(at->second);
	status(i18n::fmt(TR("MSG_RELOADED"), d->rel.c_str()));
}

void App::refresh_modified(Doc* d)
{
	if (!d)
		return;
	std::string original, work;
	util::read_text(d->src_path, original);
	util::read_text(d->dst_path, work);
	d->modified = !same_text(original, work);
}

// The work of a chapter becomes its original: for a file changed outside Binote (svn update, git pull...) or a rewrite which is now the base
void App::set_original(int index)
{
	if (!_has_project || index < 0 || index >= (int)_project.docs.size())
		return;
	auto apply = [this, index]()
	{
		Doc& d = _project.docs[index];
		std::error_code ec;
		std::filesystem::create_directories(std::filesystem::u8path(util::parent_path(d.src_path)), ec);
		std::filesystem::copy_file(std::filesystem::u8path(d.dst_path), std::filesystem::u8path(d.src_path), std::filesystem::copy_options::overwrite_existing, ec);
		std::filesystem::last_write_time(std::filesystem::u8path(d.src_path), std::filesystem::file_time_type::clock::now(), ec);
		d.modified = false;
		if (index == _cur)
			open_doc(index);
		status(i18n::fmt(TR("MSG_ORIGINAL_SET"), d.rel.c_str()));
	};
	if (index == _cur)
		guard(apply);					// the work on screen is saved first
	else
		apply();
}

void App::ask(const char* title_key, const std::string& text, const char* ok_key, std::function<void()> action)
{
	_yesno_title = TR(title_key);
	_yesno_text = text;
	// The texts of the language files are on one line: a backslash and n is a line break
	for (size_t at = _yesno_text.find("\\n"); at != std::string::npos; at = _yesno_text.find("\\n", at + 1))
		_yesno_text.replace(at, 2, "\n");
	_yesno_ok = TR(ok_key);
	_yesno_action = action;
	_yesno_cancel.clear();
	_yesno_cancel_action = nullptr;
	_open_yesno = true;
}

// File > New: a save dialog names the file, which is created empty and opened. In the folder of the open project it is a new chapter.
void App::new_file()
{
	const std::string initial = _has_project && _project.is_folder ? util::combine(_project.source_root, "new.md") : std::string();
	std::string path;
	if (!dialog::save_file_dialog(initial, path, "Texte / Markdown", "*.md;*.markdown;*.txt"))
		return;
	create_file(path);
}

bool App::create_file(const std::string& wanted)
{
	std::string path = wanted;
	if (std::filesystem::u8path(path).extension().empty())
		path += ".md";
	if (util::exists(path))
	{
		status(i18n::fmt(TR("MSG_FILE_EXISTS"), path.c_str()));
		return false;
	}
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::u8path(util::parent_path(path)), ec);
	if (!util::write_text(path, "", false))
	{
		status(i18n::fmt(TR("MSG_SAVE_FAILED"), path.c_str()));
		return false;
	}
	status(i18n::fmt(TR("MSG_CREATED"), path.c_str()));
	// In the folder of the project: a new chapter, listed after the others
	if (_has_project && _project.is_folder && std::filesystem::equivalent(std::filesystem::u8path(util::parent_path(path)), std::filesystem::u8path(_project.source_root), ec))
	{
		const std::string rel = util::file_name(path);
		_project.excluded.erase(std::remove(_project.excluded.begin(), _project.excluded.end(), rel), _project.excluded.end());
		_project.config_excluded.erase(std::remove(_project.config_excluded.begin(), _project.config_excluded.end(), rel), _project.config_excluded.end());
		refresh_project();
		for (int i = 0; i < (int)_project.docs.size(); i++)
			if (_project.docs[i].rel == rel)
				request_open_doc(i);
		return true;
	}
	return open_file_path(path);
}

// Leaves the project: the panes are emptied
void App::close_project()
{
	_has_project = false;
	_project = Project();
	_cur = -1;
	_project_words = -1;
	_chapter_words.clear();
	_headings.clear();
	History::set_root(std::string(), std::string());
	ImGuiProse::SetText(_src.editor, "");
	_tags.clear();
	_tag_view = -1;
	_tag_marks.clear();
	ImGuiProse::SetText(_dst.editor, "");
	_src.md_version = _dst.md_version = -1;
	_diff_due = ImGui::GetTime();
}

// Opens the same project again (after the data were replaced)
void App::reopen_project()
{
	if (!_has_project)
		return;
	const bool folder = _project.is_folder;
	const std::string path = folder ? _project.source_root : _project.docs[0].dst_path;
	if (folder)
		open_folder_now(path);
	else
		open_file_now(path);
}

// A file written in the folder of the project (export, merge, table of contents): it is not a chapter
void App::note_written_file(const std::string& path)
{
	if (!_has_project || !_project.is_folder)
		return;
	std::error_code ec;
	if (!std::filesystem::equivalent(std::filesystem::u8path(util::parent_path(path)), std::filesystem::u8path(_project.source_root), ec))
		return;
	const std::string current = _cur >= 0 && _cur < (int)_project.docs.size() ? _project.docs[_cur].rel : std::string();
	_project.auto_exclude(util::file_name(path));
	for (int i = 0; i < (int)_project.docs.size(); i++)
		if (_project.docs[i].rel == current)
			_cur = i;
}

void App::export_project_data()
{
	if (!_has_project)
		return;
	std::string path;
	const std::string initial = util::combine(_project.is_folder ? _project.source_root : util::parent_path(_project.docs[0].dst_path), _project.name + "-binote-data.zip");
	if (!dialog::save_file_dialog(initial, path, "ZIP", "*.zip"))
		return;
	if (std::filesystem::u8path(path).extension().empty())
		path += ".zip";
	std::string error;
	if (_project.export_data(path, error))
		status(i18n::fmt(TR("MSG_DATA_EXPORTED"), path.c_str()));
	else
		status(i18n::fmt(TR("MSG_DATA_ERROR"), error.c_str()));
}

void App::import_project_data(const std::string& archive)
{
	if (!_has_project || archive.empty())
		return;
	ask("DLG_DATA_IMPORT_TITLE", TR("DLG_DATA_IMPORT_TEXT"), "BTN_IMPORT", [this, archive]()
	{
		std::string error;
		if (_project.import_data(archive, error))
		{
			status(TR("MSG_DATA_IMPORTED"));
			reopen_project();
		}
		else
			status(i18n::fmt(TR("MSG_DATA_ERROR"), error.c_str()));
	});
}

void App::delete_project_data()
{
	if (!_has_project)
		return;
	ask("DLG_DATA_DELETE_TITLE", i18n::fmt(TR("DLG_DATA_DELETE_TEXT"), _project.name.c_str()), "BTN_DELETE_DATA", [this]()
	{
		std::string error;
		if (_project.delete_data(error))
		{
			close_project();
			status(TR("MSG_DATA_DELETED"));
		}
		else
			status(i18n::fmt(TR("MSG_DATA_ERROR"), error.c_str()));
	});
}
