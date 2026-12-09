// Binote - configurable keyboard shortcuts

#pragma once
#include "imgui.h"
#include <string>

namespace shortcuts
{
	enum Action
	{
		SC_MARK, SC_PREV_MARK, SC_NEXT_MARK, SC_NOTES, SC_NOTE, SC_TREE, SC_NEW, SC_OPEN_FILE, SC_OPEN_FOLDER, SC_SAVE, SC_FIND, SC_FIND_NEXT, SC_FIND_PREV, SC_FIND_ALL, SC_GOTO, SC_NEXT_PARA, SC_PREV_PARA, SC_NEXT_DIFF, SC_PREV_DIFF, SC_CHARMAP, SC_PIN, SC_COPY_PLAIN, SC_BOLD, SC_ITALIC, SC_LINK, SC_NBSP, SC_NNBSP, SC_WRAP, SC_READING, SC_LOG, SC_DARK, SC_HISTORY, SC_SPELL, SC_GRAMMAR, SC_PROBLEMS, SC_TYPO_PARA, SC_TYPO_CHAPTER,
		SC_COUNT
	};

	const char* Label(Action a);							// translation key of the action
	ImGuiKeyChord Get(Action a);							// 0: no shortcut
	const char* Text(Action a);								// "Ctrl+F9", for the menus
	bool Pressed(Action a);									// exact modifiers, no key repeat
	void Set(Action a, ImGuiKeyChord chord);				// the chord is taken away from the other actions
	void Load(const std::string& value);					// from settings.ini: "mark=F9;save=Ctrl+S", changed actions only
	std::string Save();
}
