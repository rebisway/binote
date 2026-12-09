// Binote - configurable keyboard shortcuts

#include "ui/shortcuts.h"
#include <cstring>

namespace shortcuts
{
	struct Def { const char* id; const char* label; const char* def; };

	static const Def DEFS[SC_COUNT] =
	{
		{ "mark", "MENU_MARK", "F9" },
		{ "prev_mark", "MENU_PREV_MARK", "F10" },
		{ "next_mark", "MENU_NEXT_MARK", "F11" },
		{ "notes", "MENU_NOTES", "Ctrl+F2" },
		{ "note", "MENU_NOTE_HERE", "Ctrl+Alt+N" },
		{ "tree", "MENU_PROJECT_TREE", "F2" },
		{ "new", "MENU_NEW", "Ctrl+N" },
		{ "open_file", "MENU_OPEN_FILE", "Ctrl+O" },
		{ "open_folder", "MENU_OPEN_FOLDER", "Ctrl+Shift+O" },
		{ "save", "MENU_SAVE", "Ctrl+S" },
		{ "find", "MENU_FIND", "Ctrl+F" },
		{ "find_next", "MENU_FIND_NEXT", "F3" },
		{ "find_prev", "MENU_FIND_PREV", "Shift+F3" },
		{ "find_all", "MENU_FIND_ALL", "Ctrl+Shift+F" },
		{ "goto", "MENU_GOTO", "Ctrl+G" },
		{ "next_para", "MENU_NEXT_PARAGRAPH", "Ctrl+Down" },
		{ "prev_para", "MENU_PREV_PARAGRAPH", "Ctrl+Up" },
		{ "next_diff", "MENU_NEXT_DIFF", "F8" },
		{ "prev_diff", "MENU_PREV_DIFF", "Shift+F8" },
		{ "charmap", "MENU_CHARMAP", "Ctrl+Shift+U" },
		{ "pin", "MENU_PIN_HERE", "Ctrl+Alt+A" },
		{ "copy_plain", "MENU_COPY_PLAIN", "Ctrl+Shift+C" },
		{ "bold", "FMT_BOLD", "Ctrl+B" },
		{ "italic", "FMT_ITALIC", "Ctrl+I" },
		{ "link", "FMT_LINK", "Ctrl+K" },
		{ "nbsp", "MENU_INSERT_NBSP", "Ctrl+Shift+Space" },
		{ "nnbsp", "MENU_INSERT_NNBSP", "Ctrl+Alt+Space" },
		{ "wrap", "MENU_WORD_WRAP", "Alt+Z" },
		{ "reading", "MENU_READING_MODE", "Ctrl+R" },
		{ "log", "MENU_LOG", "Ctrl+L" },
		{ "dark", "MENU_DARK", "Ctrl+T" },
		{ "history", "MENU_HISTORY", "Ctrl+H" },
		{ "spell", "MENU_SPELL", "Ctrl+F7" },
		{ "grammar", "MENU_GRAMMAR", "Ctrl+F8" },
		{ "problems", "MENU_PROBLEMS", "Ctrl+F9" },
		{ "typo_para", "MENU_TYPO_PARAGRAPH", "F7" },
		{ "typo_chapter", "MENU_TYPO_CHAPTER", "Shift+F7" },
	};

	static ImGuiKeyChord	Chords[SC_COUNT];
	static std::string		Texts[SC_COUNT];

	static std::string ToText(ImGuiKeyChord chord)
	{
		const ImGuiKey key = (ImGuiKey)(chord & ~ImGuiMod_Mask_);
		if (key == ImGuiKey_None)
			return "";
		std::string s;
		if (chord & ImGuiMod_Ctrl) s += "Ctrl+";
		if (chord & ImGuiMod_Shift) s += "Shift+";
		if (chord & ImGuiMod_Alt) s += "Alt+";
		const char* name = ImGui::GetKeyName(key);
		if (strcmp(name, "DownArrow") == 0) name = "Down";
		else if (strcmp(name, "UpArrow") == 0) name = "Up";
		else if (strcmp(name, "LeftArrow") == 0) name = "Left";
		else if (strcmp(name, "RightArrow") == 0) name = "Right";
		return s + name;
	}

	static ImGuiKeyChord FromText(const std::string& text)
	{
		ImGuiKeyChord mods = 0;
		size_t pos = 0;
		for (;;)
		{
			if (text.compare(pos, 5, "Ctrl+") == 0) { mods |= ImGuiMod_Ctrl; pos += 5; }
			else if (text.compare(pos, 6, "Shift+") == 0) { mods |= ImGuiMod_Shift; pos += 6; }
			else if (text.compare(pos, 4, "Alt+") == 0) { mods |= ImGuiMod_Alt; pos += 4; }
			else break;
		}
		const std::string name = text.substr(pos);
		for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++)
		{
			const std::string t = ToText(k);
			if (t == name)
				return mods | k;
		}
		return 0;
	}

	static void Assign(int a, ImGuiKeyChord chord)
	{
		Chords[a] = chord;
		Texts[a] = ToText(chord);
	}

	const char* Label(Action a)		{ return DEFS[a].label; }
	ImGuiKeyChord Get(Action a)		{ return Chords[a]; }
	const char* Text(Action a)		{ return Texts[a].c_str(); }

	bool Pressed(Action a)
	{
		const ImGuiKeyChord chord = Chords[a];
		const ImGuiKey key = (ImGuiKey)(chord & ~ImGuiMod_Mask_);
		return key != ImGuiKey_None && ImGui::GetIO().KeyMods == (chord & ImGuiMod_Mask_) && ImGui::IsKeyPressed(key, false);
	}

	void Set(Action a, ImGuiKeyChord chord)
	{
		for (int i = 0; i < SC_COUNT; i++)
			if (chord != 0 && Chords[i] == chord)
				Assign(i, 0);
		Assign(a, chord);
	}

	// Needs an ImGui context (key names)
	void Load(const std::string& value)
	{
		for (int i = 0; i < SC_COUNT; i++)
			Assign(i, FromText(DEFS[i].def));
		const std::string all = ";" + value + ";";
		for (int i = 0; i < SC_COUNT; i++)
		{
			const std::string tag = ";" + std::string(DEFS[i].id) + "=";
			const size_t p = all.find(tag);
			if (p != std::string::npos)
				Set((Action)i, FromText(all.substr(p + tag.size(), all.find(';', p + 1) - p - tag.size())));
		}
	}

	std::string Save()
	{
		std::string s;
		for (int i = 0; i < SC_COUNT; i++)
			if (Chords[i] != FromText(DEFS[i].def))
				s += (s.empty() ? "" : ";") + std::string(DEFS[i].id) + "=" + Texts[i];
		return s;
	}
}
