#include "DirProcessor.h"
#include "../Globals.h"
#include "../WebPolicy.h"
#include <vector>
#include <algorithm>
#include <string>      // For std::wstring
#include <sstream>     // For std::wstringstream
#include <format>      // For std::format

//------------------------------------------------------------------------
namespace { DirProcessor dir; }
//------------------------------------------------------------------------
std::filesystem::path DirProcessor::stripTwodots(const std::filesystem::path& path) const
{
	std::wstring spath = path.wstring();
	return spath.ends_with(L"..\\") ? spath.substr(0, spath.length() - 3) : spath;
}
//------------------------------------------------------------------------
bool DirProcessor::InitPath(const std::filesystem::path& path)
{
	mPath = GetPhysicalPath(stripTwodots(path));
	if (!std::filesystem::exists(ForFileApi(mPath)))
		return false;
	return to_int(GlobalSettings()["Extensions"]["Dirs"]) && fs::is_directory(ForFileApi(mPath));
}
//------------------------------------------------------------------------
void DirProcessor::OpenIn(IWebView& webView) const
{ 
	if (!std::filesystem::exists(ForFileApi(mPath)) || !std::filesystem::is_directory(ForFileApi(mPath)))
		return;
	const auto& dirIni = GlobalSettings().get("Directory");
	const auto cssFile = gs_IsDarkMode ? dirIni.get("CSSDark") : dirIni.get("CSS");

	const auto root = documentRoot(mPath);
	mapDomains(webView, root);
	
	std::wstring wloader(to_utf16(ReadFile(assetsPath() / L"dirviewer" / L"loader.html")));
	wloader = replacePlaceholders(wloader, {
		{L"__BASE_URL__", rootUrlPathW(mPath, root)},
		{L"__BASE_PATH__", JsStringLiteral(mPath.wstring())},
		{L"__CSS_NAME__", to_utf16(cssFile)},
		{L"__FIT_TO_SCREEN__", to_utf16(dirIni.get("FitToScreen"))},
		{L"__SHOW_NAMES__", to_utf16(dirIni.get("ShowNames"))},
		{L"__TRUNCATE_NAMES__", to_utf16(dirIni.get("TruncateNames"))},
		{L"__NAMES_UNDER_THUMBS__", to_utf16(dirIni.get("NamesUnderThumbnails"))},
		{L"__SHOW_FOLDERS__", to_utf16(dirIni.get("ShowFolders"))},
		{L"__BODY__", genBody(mPath)}
	});

	// Issue #92: folders on a network share (UNC, Windows) cannot be served
	// through the http://local.example virtual host (WebView2 cannot map
	// UNC folders, so thumbnails resolve to ERR_NAME_NOT_RESOLVED).
	// Rewrite the loader's local.example references to the host-side evh://
	// scheme, whose WebResourceRequested handler reads every file in the
	// plugin process — the same rewrite BaseFileProcessor applies to text
	// loaders. Linux needs no rewrite (ev:// serves all files host-side).
#ifdef _WIN32
	if (NeedsHostSideServing(mPath))
		wloader = ReplaceAll(wloader, L"http://local.example", L"evh://local.example");
#endif

	webView.NavigateToString(wloader.c_str());

	// The shell menu bridge (CMD_MENU) accepts only entries of this folder.
	webView.SetCurrentFileDirectory(mPath);
}
//------------------------------------------------------------------------
std::wregex DirProcessor::extensionsToMaskRegex(const std::string& exts) const
{
	auto mask = std::format(L".+\\.({})$", to_utf16(exts));
	return std::wregex(mask, std::regex_constants::icase);
}
//------------------------------------------------------------------------
std::wstring DirProcessor::genBody(const std::filesystem::path& path) const
{
	const auto& dirIni = GlobalSettings().get("Directory");
	const auto cssFile = gs_IsDarkMode ? dirIni.get("CSSDark") : dirIni.get("CSS");

	auto imageExtRe = extensionsToMaskRegex(dirIni.get("DirImageExt"));
	auto otherExtRe = extensionsToMaskRegex(dirIni.get("DirOtherExt"));

	auto folderThumb = L"http://assets.example/dirviewer/folder.png";
	auto fileThumb = L"http://assets.example/dirviewer/file.png";

	auto shouldGenDirThumbs = to_int(dirIni.get("GenDirThumbs"));
	auto dirThumbSize = to_int(dirIni.get("DirThumbSize"));
	
	std::wstringstream ss;

	std::vector<fs::directory_entry> entries;
	// Listed through the long form, so the entries carry it too; only
	// their file names reach the page.
	for (auto const& dir_entry : fs::directory_iterator(ForFileApi(path)))
		entries.push_back(dir_entry);

	// place directories before files, sort alphabetically
	std::sort(entries.begin(), entries.end(), 
		[](const fs::directory_entry& a, const fs::directory_entry& b)
		{
			if (a.is_directory() != b.is_directory())
				return a.is_directory();
			return a.path().filename().wstring() < b.path().filename().wstring();
		});
	
#ifdef _WIN32
	initGenDirThumbnails();
#endif
	
	for (auto const& dir_entry : entries)
	{
		auto fname = dir_entry.path().filename().wstring();
		// Names are data: escaped for attributes, percent-encoded in URLs.
		const auto nameAttr = HtmlEscape(fname);
		const auto nameUrl = HtmlEscape(urlPathW(dir_entry.path().filename()));
		
		// skip . and ..
		if (fname == L"." || fname == L"..")
			;
		else if (dir_entry.is_directory())
		{
#ifdef _WIN32
			std::wstring curThumb = shouldGenDirThumbs ? genDirThumbnail(dir_entry, dirThumbSize) : folderThumb;
#else
			std::wstring curThumb = folderThumb;
#endif
			ss << std::format(L"<div class=\"directory-viewer\" data-name=\"{0}\">" 
							  L"<img class=\"thumbnail\" src=\"{1}\" alt=\"{0}\"></div>", nameAttr, HtmlEscape(curThumb)).c_str();
		}
		else if (dir_entry.is_regular_file() && std::regex_match(fname, imageExtRe))
		{
			ss << std::format(L"<a href=\"{1}\" class=\"thumbnail-viewer\">"
							  L"<img class=\"thumbnail\" src=\"{1}\" alt=\"{0}\" data-name=\"{0}\"></a>", nameAttr, nameUrl).c_str();
		}
		else if (dir_entry.is_regular_file() && std::regex_match(fname, otherExtRe))
		{
			ss << std::format(L"<div class=\"file-viewer\" data-name=\"{0}\">"
				L"<img class=\"thumbnail\" src=\"{1}\" alt=\"{0}\"></div>", nameAttr, fileThumb).c_str();
		}
	}
	
#ifdef _WIN32
	shutdownGenDirThumbnails();
#endif
	
	return ss.str();
}
//------------------------------------------------------------------------
