#include "Globals.h"
#include "WebPolicy.h"
#include "Navigator.h"
#include "Processors/ProcessorRegistry.h"
#include "EdgeLister.h"
#include "WlxDetect.h"

#include <string>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <filesystem>

#ifdef _WIN32
#include "WebView/WebViewFactory.h"

#include <windows.h>
#include <tchar.h>
#include <fstream>
#include <regex>
#endif

//------------------------------------------------------------------------
ListDefaultParamStruct gs_Config;
//------------------------------------------------------------------------

#ifdef _WIN32
BOOL APIENTRY DllMain(HINSTANCE hinst, unsigned long reason, void* lpReserved)
{
	if (reason == DLL_PROCESS_ATTACH)
	{
		gs_PluginInstance = hinst;
		EdgeLister::RegisterClass(hinst);
	}
	else if (reason == DLL_PROCESS_DETACH)
	{
		// Copies of viewed documents never outlive the session.
		RemoveTempFiles();
		if (to_int(GlobalSettings()["WebView"]["CleanupOnExit"]))
		{
			// Never relative (BrowserUserDataFolder), and never throws while
			// the plugin unloads.
			const auto userDirFinal = BrowserUserDataFolder(
				ExpandEnv(to_utf16(GlobalSettings()["WebView"]["UserDir"])), GetModulePath());
			std::error_code ec;
			if (userDirFinal.is_absolute())
				fs::remove_all(userDirFinal / L"EBWebView", ec);
		}
	}

	return TRUE;
}
#endif
//------------------------------------------------------------------------
// Returns the IWebView* registered for a lister handle, or nullptr if
// the lister has been closed (its entry already erased from gs_Views).
// Decision 7 (Spike 2 — confirmed): TC's WLX callbacks fire on the
// same thread that owns the lister — we can call Navigator directly
// without the WM_COPYDATA indirection.
static IWebView* FindBackend(void* ListWin)
{
	auto it = gs_Views.find(ListWin);
	return it != gs_Views.end() ? it->second.get() : nullptr;
}
//------------------------------------------------------------------------
#ifdef _WIN32
//------------------------------------------------------------------------
// TOTAL COMMANDER FUNCTIONS
//------------------------------------------------------------------------
HWND __stdcall ListLoadW(HWND ParentWin, const wchar_t* FileToLoad, int ShowFlags)
{
	if (!FileToLoad || !FileToLoad[0])
		return nullptr;

	std::error_code ec;
	if (!std::filesystem::exists(FileToLoad, ec) || ec)
		return nullptr;

	auto processor = gsProcRegistry().FindProcessor(FileToLoad);

	if (!processor)
		return nullptr;

	gs_IsDarkMode = ShowFlags & lcp_darkmode;
	HWND hWnd = CreateWindowExA(0, EDGE_LISTER_CLASS, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
								0, 0, 0, 0, ParentWin, nullptr, gs_PluginInstance, nullptr);

	if (!hWnd)
		return nullptr;

	// Quick-view detection (no ShowFlags bit exists for this): a WS_CHILD
	// ParentWin means the embedded Ctrl+Q panel, a top-level ParentWin means
	// the standalone F3 lister. Recorded synchronously so the async WebView2
	// callback below sees it; per-view so mixed F3 + quick-view windows
	// coexist.
	gs_QuickView[hWnd] = ParentWin != nullptr && (GetWindowLong(ParentWin, GWL_STYLE) & WS_CHILD) != 0;

	// Queue WebView2 init. The synchronous return is whether the call was
	// queued; the async callback either populates gs_Views[hWnd] on
	// success or DestroyWindow(hWnd) on failure. Either way we return
	// the HWND to TC.
	HRESULT hr = CreateWebView(hWnd, FileToLoad, processor);
	if (FAILED(hr))
	{
		if (to_int(GlobalSettings()["WebView"]["ShowErrorBoxes"]))
		{
			wchar_t fullMsg[1024];
			swprintf_s(fullMsg,
				L"WebView2 setup could not be queued. HRESULT: 0x%08lX.",
				static_cast<unsigned long>(hr));
			MessageBoxW(hWnd, fullMsg, L"EdgeViewer: cannot create WebView2", MB_ICONERROR);
		}
		DestroyWindow(hWnd);
		gs_QuickView.erase(hWnd);
		return nullptr;
	}

	return hWnd;
}
//------------------------------------------------------------------------
HWND __stdcall ListLoad(HWND ParentWin, const char* FileToLoad, int ShowFlags)
{
	if (!FileToLoad || !FileToLoad[0])
		return nullptr;
	return ListLoadW(ParentWin, to_utf16(FileToLoad).c_str(), ShowFlags);
}
//------------------------------------------------------------------------
int __stdcall ListLoadNextW(HWND ParentWin, HWND ListWin, const wchar_t* FileToLoad, int ShowFlags)
{
	if (!FileToLoad || !FileToLoad[0])
		return LISTPLUGIN_ERROR;

	std::error_code ec;
	if (!std::filesystem::exists(FileToLoad, ec) || ec)
		return LISTPLUGIN_ERROR;

	if (!gsProcRegistry().FindProcessor(FileToLoad))
		return LISTPLUGIN_ERROR;

	gs_IsDarkMode = ShowFlags & lcp_darkmode;
	gs_QuickView[ListWin] = ParentWin != nullptr && (GetWindowLong(ParentWin, GWL_STYLE) & WS_CHILD) != 0;
	if (IWebView* webView = FindBackend(ListWin))
		return Navigator(*webView).Open(FileToLoad) ? LISTPLUGIN_OK : LISTPLUGIN_ERROR;
	// Falls through silently if the lister has been closed — TC may
	// re-invoke ListLoadNextW after ListCloseWindow during teardown.
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
int __stdcall ListLoadNext(HWND ParentWin, HWND ListWin, const char* FileToLoad, int ShowFlags)
{
	if (!FileToLoad || !FileToLoad[0])
		return LISTPLUGIN_ERROR;
	return ListLoadNextW(ParentWin, ListWin, to_utf16(FileToLoad).c_str(), ShowFlags);
}
//------------------------------------------------------------------------
void __stdcall ListCloseWindow(HWND ListWin)
{
	if (gs_Views.find(ListWin) != gs_Views.end())
	{
		gs_Views[ListWin]->Close();
		gs_Views.erase(ListWin);
	}
	gs_QuickView.erase(ListWin);
	PostMessage(ListWin, WM_CLOSE, 0, 0);
}
//------------------------------------------------------------------------
void __stdcall ListGetDetectString(char* DetectString, int maxlen)
{
	// called after ListSetDefaultParams(), so the ini file should be OK
	// strcpy_s would abort on overflow; copy whole extension tokens and
	// surface omitted ones instead of truncating mid-extension.
	if (maxlen <= 0)
		return;
	const auto str = BuildDetectString(GlobalSettings());
	if (!CopyDetectStringBounded(str, DetectString, maxlen))
	{
		MessageBoxA(nullptr,
			"Some file extensions were omitted from the Total Commander "
			"detect string because it exceeds the maximum allowed length. "
			"Trim the [Extensions] section in edgeviewer.ini to restore them.",
			"EdgeViewer: detect string truncated", MB_ICONWARNING);
	}
}
//------------------------------------------------------------------------
int __stdcall ListSearchTextW(HWND ListWin, const wchar_t* SearchString, int SearchParameter)
{
	// A null search string (TC resets/cancels the search) means nothing
	// to find. Bail before std::format: formatting a null wchar_t*
	// throws format_error, which would cross the DLL boundary and
	// terminate the host process.
	if (!SearchString || !SearchString[0])
		return LISTPLUGIN_OK;
	// Search parameters arrive after the search string; pack them
	// the same way the loader expects (parameter, then pattern).
	std::wstring toSend = std::format(L"{} {}", SearchParameter, SearchString);
	if (IWebView* webView = FindBackend(ListWin))
	{
		// Inline the parse: the old WM_COPYDATA path produced
		// `toSend` and handed it to Navigator::Search which then
		// re-parsed. Doing the parse here avoids the round-trip.
		size_t i = toSend.find_first_of(L' ');
		int params = std::stoi(toSend.substr(0, i));
		std::wstring pattern = toSend.substr(i + 1);
		Navigator(*webView).Search(pattern, params);
	}
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
int __stdcall ListSearchText(HWND ListWin, const char* SearchString, int SearchParameter)
{
	if (!SearchString || !SearchString[0])
		return LISTPLUGIN_OK;
	return ListSearchTextW(ListWin, to_utf16(SearchString).c_str(), SearchParameter);
}
//------------------------------------------------------------------------
int __stdcall ListPrintW(HWND ListWin, const wchar_t* FileToPrint, const wchar_t* DefPrinter, int PrintFlags, RECT* Margins)
{
	if (IWebView* webView = FindBackend(ListWin))
		Navigator(*webView).Print();
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
int __stdcall ListPrint(HWND ListWin, const char* FileToPrint, const char* DefPrinter, int PrintFlags, RECT* Margins)
{
	// FileToPrint/DefPrinter are unused by the backend (Print() takes no
	// path); forward empty strings for nulls so to_utf16 never sees one.
	return ListPrintW(ListWin,
		FileToPrint ? to_utf16(FileToPrint).c_str() : L"",
		DefPrinter ? to_utf16(DefPrinter).c_str() : L"", PrintFlags, Margins);
}
//------------------------------------------------------------------------
void __stdcall ListSetDefaultParams(ListDefaultParamStruct* dps)
{
}
//------------------------------------------------------------------------
int __stdcall ListSendCommand(HWND ListWin, int Command, int Parameter)
{
	return 0;
}
//------------------------------------------------------------------------

#else // _WIN32

//------------------------------------------------------------------------
// TOTAL COMMANDER FUNCTIONS (Linux)
// Double Commander loads the plugin via dlsym, so every export must be
// extern "C". The lister handles are the GtkWidget* DC passes in — kept
// as void* here to avoid dragging GTK types into this shared file.
//------------------------------------------------------------------------
#include <QGuiApplication>
#include <QLayout>
#include <QPalette>
#include <QStyleHints>
#include <QWidget>

// ComputeDarkMode: DC's Qt6 WLX caller does not propagate the
// `lcp_darkmode` (0x80) bit in ShowFlags on Linux (see
// `openspec/changes/fix-linux-dark-mode-fallback/` for the diagnostic
// that confirmed this). As a fallback we ask Qt for the system color
// scheme via QGuiApplication::styleHints()->colorScheme() (Qt 6.5+,
// gated below; on Qt < 6.5 we approximate from the platform-theme
// palette, keeping the Qt 6.4 build floor). This reflects the active
// KDE/GNOME/XFCE palette via the platform theme plugin. The Windows
// side stays unchanged: TC does propagate the bit and we sample it
// once per ListLoad. On both platforms the mode is sampled at load
// time only — no real-time palette swap (existing listers keep their
// current CSS until the next load).
static bool ComputeDarkMode(int showFlags)
{
    if (showFlags & lcp_darkmode)
        return true;
    // Explicit cast: QGuiApplication::instance() shadows
    // QCoreApplication::instance() at the QGuiApplication scope, but the
    // deduction can pick up the base class in some include orders, which
    // would make styleHints() unavailable.
    auto* gui = static_cast<QGuiApplication*>(QGuiApplication::instance());
    if (gui)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        auto* hints = gui->styleHints();
        if (hints && hints->colorScheme() == Qt::ColorScheme::Dark)
            return true;
#else
        // Qt < 6.5 has no QStyleHints::colorScheme(); approximate from the
        // platform-theme palette (dark = window lightness below 128). Same
        // graceful degradation as before — dark mode simply stays undetected
        // when the platform theme reports nothing usable.
        const QColor window = gui->palette().color(QPalette::Window);
        if (window.isValid() && window.lightness() < 128)
            return true;
#endif
    }
    return false;
}
// DC's WLX interface passes filenames as PWideChar, which on Linux is a
// UTF-16 string (2-byte code units, like Windows), while GCC's wchar_t
// is 32-bit. Reading the buffer as wchar_t merges two code units into
// one invalid codepoint (std::wstring_convert would throw range_error).
// Decode the 16-bit units into a real wstring of Unicode codepoints.
static std::wstring FromDcWide(const wchar_t* s)
{
	std::wstring out;
	if (!s)
		return out;
	const char16_t* u = reinterpret_cast<const char16_t*>(s);
	while (uint32_t c = *u++)
	{
		if (c >= 0xD800 && c <= 0xDBFF)
		{
			const uint32_t lo = *u++;
			if (lo >= 0xDC00 && lo <= 0xDFFF)
				c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
		}
		out += static_cast<wchar_t>(c);
	}
	return out;
}

//------------------------------------------------------------------------
// Shared body of ListLoadW / ListLoad (narrow variant decodes first).
static void* DoListLoad(void* ParentWin, const std::wstring& wfile, int ShowFlags)
{
	if (wfile.empty())
		return nullptr;

	const auto fsp = fs::path(to_utf8(wfile));
	std::error_code ec;
	if (!fs::exists(fsp, ec) || ec)
		return nullptr;

	auto processor = gsProcRegistry().FindProcessor(fsp);

	if (!processor)
		return nullptr;

	gs_IsDarkMode = ComputeDarkMode(ShowFlags);

	void* pluginWin = EdgeLister::Create(ParentWin, wfile, processor);
	if (!pluginWin)
		return nullptr;

	return pluginWin;
}
//------------------------------------------------------------------------
extern "C" void* ListLoadW(void* ParentWin, const wchar_t* FileToLoad, int ShowFlags)
{
	return DoListLoad(ParentWin, FromDcWide(FileToLoad), ShowFlags);
}
//------------------------------------------------------------------------
extern "C" void* ListLoad(void* ParentWin, const char* FileToLoad, int ShowFlags)
{
	if (!FileToLoad || !FileToLoad[0])
		return nullptr;
	return DoListLoad(ParentWin, to_utf16(FileToLoad), ShowFlags);
}
//------------------------------------------------------------------------
extern "C" int ListLoadNextW(void* ParentWin, void* ListWin, const wchar_t* FileToLoad, int ShowFlags)
{
	if (!FileToLoad)
		return LISTPLUGIN_ERROR;
	const auto wfile = FromDcWide(FileToLoad);
	if (wfile.empty())
		return LISTPLUGIN_ERROR;

	const auto fsp = fs::path(to_utf8(wfile));
	std::error_code ec;
	if (!fs::exists(fsp, ec) || ec)
		return LISTPLUGIN_ERROR;

	if (!gsProcRegistry().FindProcessor(fsp))
		return LISTPLUGIN_ERROR;

	gs_IsDarkMode = ComputeDarkMode(ShowFlags);
	if (!EdgeLister::OpenIn(ListWin, wfile))
		return LISTPLUGIN_ERROR;
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
extern "C" int ListLoadNext(void* ParentWin, void* ListWin, const char* FileToLoad, int ShowFlags)
{
	if (!FileToLoad)
		return LISTPLUGIN_ERROR;
	const auto wfile = to_utf16(FileToLoad);
	if (wfile.empty())
		return LISTPLUGIN_ERROR;

	const auto fsp = fs::path(to_utf8(wfile));
	std::error_code ec;
	if (!fs::exists(fsp, ec) || ec)
		return LISTPLUGIN_ERROR;

	if (!gsProcRegistry().FindProcessor(fsp))
		return LISTPLUGIN_ERROR;

	gs_IsDarkMode = ComputeDarkMode(ShowFlags);
	if (!EdgeLister::OpenIn(ListWin, wfile))
		return LISTPLUGIN_ERROR;
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
extern "C" void ListCloseWindow(void* ListWin)
{
	if (gs_Views.find(ListWin) != gs_Views.end())
	{
		gs_Views[ListWin]->Close();
		gs_Views.erase(ListWin);
	}
}
//------------------------------------------------------------------------
extern "C" void ListGetDetectString(char* DetectString, int maxlen)
{
	// called after ListSetDefaultParams(), so the ini file should be OK
	// Boundary-aware copy: keep whole extension tokens, never cut mid-extension.
	CopyDetectStringBounded(BuildDetectString(GlobalSettings()), DetectString, maxlen);
}
//------------------------------------------------------------------------
extern "C" int ListSearchTextW(void* ListWin, const wchar_t* SearchString, int SearchParameter)
{
	auto pattern = FromDcWide(SearchString);
	if (IWebView* webView = FindBackend(ListWin))
		Navigator(*webView).Search(pattern, SearchParameter);
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
extern "C" int ListSearchText(void* ListWin, const char* SearchString, int SearchParameter)
{
	if (!SearchString || !SearchString[0])
		return LISTPLUGIN_OK;
	auto pattern = to_utf16(SearchString);
	if (IWebView* webView = FindBackend(ListWin))
		Navigator(*webView).Search(pattern, SearchParameter);
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
extern "C" int ListPrintW(void* ListWin, const wchar_t* FileToPrint, const wchar_t* DefPrinter, int PrintFlags, void* Margins)
{
	if (IWebView* webView = FindBackend(ListWin))
		Navigator(*webView).Print();
	return LISTPLUGIN_OK;
}
//------------------------------------------------------------------------
extern "C" int ListPrint(void* ListWin, const char* FileToPrint, const char* DefPrinter, int PrintFlags, void* Margins)
{
	return ListPrintW(ListWin, nullptr, nullptr, PrintFlags, Margins);
}
//------------------------------------------------------------------------
extern "C" void ListSetDefaultParams(ListDefaultParamStruct* dps)
{
}
//------------------------------------------------------------------------
extern "C" int ListSendCommand(void* ListWin, int Command, int Parameter)
{
	return 0;
}
//------------------------------------------------------------------------

#endif // _WIN32
