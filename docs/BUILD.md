# Building Binote

## What you need

| Item | Notes |
|---|---|
| A C++17 compiler | Visual Studio (the `binote.sln` solution), or any MSVC toolchain with CMake |
| CMake 3.16 or later | with Ninja or the Visual Studio generator |
| The folder of the third party libraries | see below |
| Python 3.12 or later | **optional**: only to run scripts and the grammar engine; Binote runs without it |

Binote runs on Windows and Linux; this page is about Windows. For Linux and the Debian package, see [Building on Linux](BUILD-LINUX.md).

## The third party libraries

Clone the repository with its submodules: `git clone --recursive https://github.com/rebisway/binote.git` (or `git submodule update --init` in a clone made without them). Everything Binote needs is then in the repository, in `third/`, each with its own license:

| Path | Content |
|---|---|
| `third/imgui-widgets/` | submodule [imgui-widgets](https://github.com/rebisway/imgui-widgets): `imgui-md` (Markdown, with md4c) and `imgui-prose` (the text editor) |
| `third/grammar-engine/` | submodule [grammar-engine](https://github.com/rebisway/grammar-engine): the Python grammar engine and its lexicons |
| `third/imgui-app/` | submodule [imgui-app](https://github.com/rebisway/imgui-app): window, graphics API (Vulkan when the system has it, else OpenGL 3.3; `--renderer opengl` or the variable `IMGUI_APP_RENDERER` force one), main loop, test driver, Dear ImGui and GLFW |
| `third/ImGuiColorTextEdit/` | `TextEditor.cpp` and its header, the editor of the scripts |
| `third/stb/` | `stb_image.h` and `stb_image_write.h` |
| `third/python/` | the Python headers (stable ABI, `Py_LIMITED_API` 3.12) and `lib/python3.lib`, the import library of `python3.dll` |

When a submodule is missing, the build takes the folder of the same name beside the repository (`../imgui-widgets`, `../grammar-engine`): this is the way to work on a component and on Binote at the same time. CMake: `BINOTE_IMGUI_WIDGETS_DIR`, `BINOTE_GRAMMAR_ENGINE_DIR`; Visual Studio: `WidgetsDir`, `GrammarEngineDir`.

Hunspell (`binote-app/third/hunspell`) is compiled with Binote; the fonts are in `binote-app/fonts`.

## With CMake and Ninja

Open a Visual Studio developer prompt (or call `vcvars64.bat`), then:

```
cd binote-app
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The executable is `binote-app/build/binote.exe`. The default build type is Release. imgui-widgets is built as a subproject, without its demos.

## With Visual Studio

Open `binote.sln`, choose `Release` and `x64`, build. From a prompt:

```
MSBuild.exe binote.sln /p:Configuration=Release /p:Platform=x64
```

## What is copied beside the executable

At every build (also when only a resource changed) the folders below are copied to the folder of the executable:

| Folder | Content |
|---|---|
| `fonts/` | the DejaVu and Roboto fonts |
| `dict/` | the Hunspell dictionaries: French in the repository, the others (English, Spanish, German, Italian, Portuguese, Polish, Czech, Russian) downloaded by the build into `bin/Release/dict` with their licenses (`tools/fetch-dictionaries.ps1`, needs PowerShell and a network the first time; without them the build goes on with French only) |
| `icons/` | the icons |
| `scripts/` | the delivered Python scripts and their library |
| `lexicon/` | the lexicon of the C++ grammar checker |
| `lang/` | the interface languages |
| `grammar-engine/` | the Python grammar engine (the package itself), copied from `grammar_engine` of grammar-engine |

The dictionaries are also searched in `%AppData%\Binote\dict`, and in the extensions of LibreOffice (listed apart in the menu).

## Python is optional

Binote does not link against a fixed Python: `python3.dll` is delay-loaded, so the executable starts on a machine without Python. The first script, or the first grammar check, loads it. When it is not there the scripts are unavailable and the grammar falls back on the C++ checker (`src/analysis/grammar.*`). Python is not needed to build.

## Checking the engine alone

The grammar engine is independent: `cd third/grammar-engine`, then `python -m unittest discover -s tests`. No build is needed.
