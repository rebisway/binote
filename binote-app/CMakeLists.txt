cmake_minimum_required(VERSION 3.16)
project(binote LANGUAGES C CXX)
if(WIN32)
	enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Third party code in ../third: Dear ImGui, ImGuiColorTextEdit, the stb headers; on Windows GLFW (prebuilt for Visual Studio x64)
# and the headers of Python (Linux: packages of the system)
set(THIRD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third")
# imgui-app: window, graphics API (Vulkan or OpenGL), main loop, test driver, Dear ImGui and GLFW (the common sibling folder, else the submodule)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../imgui-app/CMakeLists.txt")
	set(IMGUI_APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../imgui-app")
else()
	set(IMGUI_APP_DIR "${THIRD_DIR}/imgui-app")
endif()
set(IMGUI_DIR "${IMGUI_APP_DIR}/third/imgui")

# imgui-widgets (imgui_md, imgui_prose) and grammar-engine: submodules in ../third, else the sibling folders of the repository
foreach(lib imgui-widgets grammar-engine)
	string(TOUPPER "BINOTE_${lib}_DIR" var)
	string(REPLACE "-" "_" var "${var}")
	if(EXISTS ${THIRD_DIR}/${lib}/README.md)
		set(${var} "${THIRD_DIR}/${lib}" CACHE PATH "Folder of ${lib}")
	else()
		set(${var} "${CMAKE_CURRENT_SOURCE_DIR}/../../${lib}" CACHE PATH "Folder of ${lib}")
	endif()
endforeach()
set(IMGUI_WIDGETS_IMGUI_DIR ${IMGUI_DIR} CACHE PATH "" FORCE)
add_subdirectory(${BINOTE_IMGUI_WIDGETS_DIR} imgui-widgets)
add_subdirectory(${IMGUI_APP_DIR} imgui-app)
set(TYPO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(../typography-engine typography-engine)

# Hunspell (spelling), compiled with Binote
file(GLOB HUNSPELL_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/third/hunspell/*.cxx)
add_library(hunspell STATIC ${HUNSPELL_SOURCES})
target_compile_definitions(hunspell PUBLIC HUNSPELL_STATIC)
target_include_directories(hunspell PUBLIC third/hunspell)
if(MSVC)
	target_compile_options(hunspell PRIVATE /w)
endif()

add_executable(binote
	src/main.cpp
	src/ui/bridge.cpp
	src/ui/app.cpp
	src/ui/app_charmap.cpp
	src/ui/app_export.cpp
	src/export/exporter.cpp
	src/ui/app_notes.cpp
	src/ui/shortcuts.cpp
	src/ui/app_names.cpp
	src/ui/app_problems.cpp
	src/ui/app_style_extra.cpp
	src/ui/app_script.cpp
	src/ui/app_links.cpp
	src/ui/app_format.cpp
	src/ui/app_tags.cpp
	src/ui/app_vcs.cpp
	src/vcs/vcs.cpp
	src/ui/app_ui.cpp
	src/analysis/grammar.cpp
	src/analysis/lexicon.cpp
	src/common/i18n.cpp
	src/project/project.cpp
	src/script/pyscript.cpp
	src/project/search.cpp
	src/analysis/spell.cpp
	src/analysis/style.cpp
	src/project/text.cpp
	src/common/util.cpp
	src/common/dialog.cpp
	src/common/lang.cpp
	src/common/logger.cpp
	src/common/update_check.cpp
	src/common/strings.cpp
	${THIRD_DIR}/ImGuiColorTextEdit/TextEditor.cpp
)
if(WIN32)
	target_sources(binote PRIVATE binote.rc)
endif()
target_include_directories(binote PRIVATE src ${THIRD_DIR}/ImGuiColorTextEdit ${THIRD_DIR})
target_link_libraries(binote PRIVATE imgui_app)
# ImGuiColorTextEdit (editor of the scripts) is third party code: no warnings
set_source_files_properties(${THIRD_DIR}/ImGuiColorTextEdit/TextEditor.cpp PROPERTIES COMPILE_OPTIONS "$<IF:$<BOOL:${MSVC}>,/w,-w>")
# Python scripts: stable ABI (Py_LIMITED_API 3.12), so any Python >= 3.12 installed on the computer works. On Windows python3.dll is loaded when the first script runs.
if(WIN32)
	target_include_directories(binote PRIVATE ${THIRD_DIR}/python/include)
	target_link_libraries(binote PRIVATE ${THIRD_DIR}/python/lib/python3.lib delayimp
		gdi32 shell32 user32 ole32 comdlg32 winhttp)
	target_link_options(binote PRIVATE /DELAYLOAD:python3.dll)
else()
	find_package(Python3 3.12 REQUIRED COMPONENTS Interpreter Development.Embed)
	target_include_directories(binote PRIVATE ${Python3_INCLUDE_DIRS})
	# The stb headers are in third/stb; GLFW and OpenGL come with imgui-app
	find_package(Threads REQUIRED)
	target_link_libraries(binote PRIVATE Python3::Python Threads::Threads ${CMAKE_DL_LIBS})
endif()
target_link_libraries(binote PRIVATE hunspell imgui_md imgui_prose typo)
if(MSVC)
	target_compile_options(binote PRIVATE /utf-8 /Zc:char8_t- /W3 /wd4244 /wd4267 /wd4996 /wd4305)
	target_compile_definitions(binote PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

# The dictionaries which are not in the repository are downloaded during the build
if(WIN32)
	set(FETCH_DICTIONARIES powershell -NoProfile -ExecutionPolicy Bypass -File ${CMAKE_CURRENT_SOURCE_DIR}/tools/fetch-dictionaries.ps1 -Output)
else()
	set(FETCH_DICTIONARIES ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/fetch_dictionaries.py)
endif()

# Resources beside the executable (copied at every build, also when only a resource changed)
add_custom_target(binote_resources ALL
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fonts $<TARGET_FILE_DIR:binote>/fonts
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/dict $<TARGET_FILE_DIR:binote>/dict
	COMMAND ${FETCH_DICTIONARIES} $<TARGET_FILE_DIR:binote>/dict
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/icons $<TARGET_FILE_DIR:binote>/icons
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/scripts $<TARGET_FILE_DIR:binote>/scripts
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/lexicon $<TARGET_FILE_DIR:binote>/lexicon
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/lang $<TARGET_FILE_DIR:binote>/lang
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/../typography-engine/profiles $<TARGET_FILE_DIR:binote>/typography
	COMMAND ${CMAKE_COMMAND} -E remove_directory $<TARGET_FILE_DIR:binote>/grammar-engine
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${BINOTE_GRAMMAR_ENGINE_DIR}/grammar_engine $<TARGET_FILE_DIR:binote>/grammar-engine)
add_dependencies(binote_resources binote)

# ---------------------------------------------------------------------------------------------
# Linux: installation and Debian package (see linux/build-deb.sh)
# The program finds its resources beside the executable (through /proc/self/exe, which follows
# the link of /usr/bin), so everything goes in /usr/lib/binote.
# ---------------------------------------------------------------------------------------------
if(UNIX AND NOT APPLE)
	set(BINOTE_LIB lib/binote)
	install(TARGETS binote RUNTIME DESTINATION ${BINOTE_LIB})
	# taken from the folder of the build: it holds the downloaded dictionaries
	foreach(resource fonts dict icons scripts lexicon lang typography grammar-engine)
		install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${resource}/ DESTINATION ${BINOTE_LIB}/${resource}
			PATTERN "__pycache__" EXCLUDE PATTERN "*.pyc" EXCLUDE)
	endforeach()
	install(CODE "
		file(MAKE_DIRECTORY \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin\")
		execute_process(COMMAND \${CMAKE_COMMAND} -E create_symlink ../${BINOTE_LIB}/binote \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/bin/binote\")
	")
	# the desktop file has the same name as the AppStream id, so the software centers link the two
	install(FILES linux/binote.desktop DESTINATION share/applications RENAME com.rebisway.binote.desktop)
	install(FILES linux/binote.metainfo.xml DESTINATION share/metainfo RENAME com.rebisway.binote.metainfo.xml)
	foreach(size 16 32 48 256)
		install(FILES icons/binote-${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME binote.png)
	endforeach()
	install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE DESTINATION share/doc/binote RENAME copyright)

	# the version comes from src/common/version.h
	file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/src/common/version.h version_line REGEX "^#define BINOTE_VERSION ")
	string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" BINOTE_VERSION "${version_line}")

	set(CPACK_PACKAGE_NAME "binote")
	set(CPACK_PACKAGE_VERSION "${BINOTE_VERSION}")
	set(CPACK_PACKAGE_CONTACT "Thomas Gourgnier <contact@rebisway.com>")
	set(CPACK_PACKAGE_VENDOR "Rebisway")
	set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Writing with spelling, grammar and style checking, version tracking and dual view rewriting")
	set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/rebisway/binote")
	set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
	set(CPACK_STRIP_FILES ON)
	set(CPACK_GENERATOR "DEB")
	set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
	set(CPACK_DEBIAN_PACKAGE_SECTION "editors")
	set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
	# Python 3.12 or later: the program uses its stable ABI and needs the standard library
	# libgl1: libGL.so.1 may be loaded at the start (dlopen), which the computed dependencies do not show
	set(CPACK_DEBIAN_PACKAGE_DEPENDS "python3 (>= 3.12), libgl1")
	set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "zenity | kdialog, curl, xdg-utils")
	set(CPACK_DEBIAN_PACKAGE_SUGGESTS "git, subversion, fonts-noto-cjk")
	# see linux/portable-python.sh
	if(NOT CMAKE_VERSION VERSION_LESS 3.19)
		set(CPACK_BINOTE_LINUX_DIR ${CMAKE_CURRENT_SOURCE_DIR}/linux)
		set(CPACK_POST_BUILD_SCRIPTS ${CMAKE_CURRENT_SOURCE_DIR}/linux/portable_python.cmake)
	endif()
	include(CPack)
endif()
