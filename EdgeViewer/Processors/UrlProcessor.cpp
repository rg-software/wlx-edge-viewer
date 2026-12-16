#include "UrlProcessor.h"
#include "../Globals.h"
#include "ProcessorRegistry.h"
#include "../WebPolicy.h"
#include <regex>
#include <filesystem>
//------------------------------------------------------------------------
namespace { UrlProcessor url; }
//------------------------------------------------------------------------
bool UrlProcessor::InitPath(const std::filesystem::path& path)
{
	mPath = GetPhysicalPath(path);
	if (!std::filesystem::exists(ForFileApi(mPath)))
		return false;
	if (!std::filesystem::is_regular_file(ForFileApi(mPath)))
		return false;
	return isType(path.extension(), "URL");
}
//------------------------------------------------------------------------
// Shown instead of a shortcut target that is not followed; the target is
// displayed as text only.
std::wstring UrlProcessor::refusedPage(const std::string& url)
{
	std::wstring text;
	for (wchar_t c : to_utf16(url))
	{
		switch (c)
		{
		case L'&': text += L"&amp;"; break;
		case L'<': text += L"&lt;"; break;
		case L'>': text += L"&gt;"; break;
		case L'"': text += L"&quot;"; break;
		default: text += c;
		}
	}
	return L"<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head>"
	       L"<body style=\"font-family:sans-serif\"><p>This internet shortcut points to</p>"
	       L"<pre style=\"white-space:pre-wrap\">" + text + L"</pre>"
	       L"<p>Only web pages (http, https) and local files are opened in the viewer.</p></body></html>";
}
//------------------------------------------------------------------------
void UrlProcessor::OpenIn(IWebView& webView) const
{ 
	if (!std::filesystem::exists(ForFileApi(mPath)) || !std::filesystem::is_regular_file(ForFileApi(mPath)))
		return;
	std::ifstream file(ForFileApi(mPath));
	if (!file.good())
		return;
	
	for(std::string line; std::getline(file, line); )
		if (line.starts_with("URL="))
		{
			auto url = line.substr(4);
			// Strip trailing \r (Windows-style \r\n line endings in
			// .url files — std::getline strips \n but leaves \r).
			while (!url.empty() && url.back() == '\r')
				url.pop_back();

			// The target comes from a possibly downloaded file and is opened
			// on selection: follow local files and web pages only
			// (ClassifyShortcutUrl), never a network path or another scheme.
			std::string localPath;
			switch (ClassifyShortcutUrl(url, localPath))
			{
			case ShortcutTarget::LocalFile:
				gsProcRegistry().LoadAndOpen(std::filesystem::path(to_utf16(localPath)), webView);
				break;
			case ShortcutTarget::Web:
				mapDomains(webView, documentRoot(mPath.parent_path()));
				webView.Navigate(to_utf16(url).c_str());
				break;
			case ShortcutTarget::Refused:
				webView.NavigateToString(refusedPage(url));
				break;
			}

			return;
		}
}
//------------------------------------------------------------------------
