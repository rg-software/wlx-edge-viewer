#pragma once

#include <filesystem>

#include "ProcessorInterface.h"

// URL shortcut: a text file containing a line like
// URL=https://my-website.com/document.html
// 
// Find the URL target, then:
// - open it as a local file if it is a file: URL naming a local path
// - navigate to it if it is an http/https URL
// - otherwise show the target as text (see ClassifyShortcutUrl)
//------------------------------------------------------------------------
class UrlProcessor : public ProcessorInterface
{
public:
	virtual bool InitPath(const std::filesystem::path& path);
	virtual void OpenIn(IWebView& webView) const;

private:
	static std::wstring refusedPage(const std::string& url);
	std::filesystem::path mPath;
};
//------------------------------------------------------------------------
