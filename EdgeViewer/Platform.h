#pragma once

#include <filesystem>
#include <string>

//------------------------------------------------------------------------
// Platform-agnostic surface for filesystem, environment, and temporary
// file helpers that previously lived in Globals.{h,cpp} as direct
// Win32 calls. Each implementation (Platform_Win.cpp / Platform_Linux.cpp)
// provides the platform-specific backing.
namespace fs = std::filesystem;

std::wstring GetModulePath();
std::wstring ExpandEnv(const std::wstring& path);
std::wstring GetPhysicalPathForLink(const fs::path& path);
std::wstring GetPhysicalPath(const fs::path& path);
// True when the (already-normalized) path lives on a network share rather
// than a local volume. On Windows this distinguishes UNC paths
// (\\server\share\...) which the WebView2 virtual-host mapping cannot serve
// (the renderer has no credentials for the share), so processors then route
// content through the host-side evh:// scheme. On Linux every mounted share
// is a local path and the ev:// handler reads host-side, so it is always
// false there.
bool IsNetworkPath(const fs::path& path);
// The form of `path` to hand to a file system API. Total Commander passes
// paths beyond MAX_PATH without the \\?\ prefix, and neither Win32 nor
// MSVC's std::filesystem adds it for a process that is not long-path
// aware, so every open/stat/list of a viewed file or folder goes through
// this. Windows: the full path, prefixed with \\?\ (or \\?\UNC\) when it
// is long; elsewhere: unchanged. Use it only for the call; keep the
// plain form for URLs and display.
fs::path ForFileApi(const fs::path& path);
// True when the document must be served by the plugin itself (the
// host-side evh:// scheme) rather than through the engine's virtual-host
// folder mapping: on Windows, network shares and paths too long for it.
// Always false on Linux, where ev:// serves everything host-side.
bool NeedsHostSideServing(const fs::path& path);
// Pure string part of ForFileApi, portable for tests: `absolute` (a full
// path with backslashes) as an extended-length path when it reaches
// `limit` characters; \\?\ and \\.\ paths and relative ones unchanged.
std::wstring ExtendedLengthForm(const std::wstring& absolute, size_t limit);
std::wstring GenTempFile(const fs::path& path, const std::wstring& ext);
#ifdef _WIN32
// A new, empty folder below %TEMP% with a random name (EdgeViewer-<128
// random bits>), registered for RemoveTempFiles. A folder given to the web
// engine (a virtual host mapping) then holds one file only, never other
// programs' files from %TEMP%. Empty path on failure.
fs::path NewTempFolder();
#endif
void RemoveTempFiles();
std::wstring PickFolder(const void* parentWindow, const std::wstring& defaultFolder = L"");	// empty string = user cancelled
//------------------------------------------------------------------------
