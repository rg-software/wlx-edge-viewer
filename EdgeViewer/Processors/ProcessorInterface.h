#pragma once

#include "../IWebView.h"
#include "../WebPolicy.h"
#include <filesystem>
#include <vector>

//------------------------------------------------------------------------
class ProcessorInterface
{
public:
	ProcessorInterface();
	// Unregisters from the global registry: test-local processors must
	// not leave dangling entries behind for later FindProcessor scans.
	virtual ~ProcessorInterface();
	virtual bool InitPath(const std::filesystem::path& path) = 0;
	virtual void OpenIn(IWebView& webView) const = 0;

	// Manual encoding selection (issue #66): only HTML and MHT views can
	// re-decode their source bytes, so only they host the native
	// "Encoding" submenu extension of the engine's right-click menu.
	virtual bool supportsEncodingOverride() const { return false; }
	// Privileged JS->host commands this processor's loader page needs
	// (HostCommand bits, WebPolicy.h). Default: none. A view showing a
	// document that is not the plugin's own loader must never get any.
	virtual unsigned hostCommands() const { return 0; }

	using WStrPair = std::pair<std::wstring, std::wstring>;
	std::wstring replacePlaceholders(const std::wstring& tpl, const std::vector<WStrPair>& pairs) const;
	bool isType(const std::filesystem::path& ext, const std::string& type) const;

protected:
	std::string urlPath(const std::filesystem::path& path) const;
	std::wstring urlPathW(const std::filesystem::path& path) const;
	void mapDomains(IWebView& webView, const std::filesystem::path& rootPath) const;
	// The folder served as http://local.example/ for a document in `folder`
	// ([WebView] DocumentRoot): the folder itself by default, so a page can
	// reach its own folder and below but nothing else on the disk; with
	// DocumentRoot=drive the root of its drive (the behaviour before the
	// setting existed, for documents that link into parent folders).
	std::filesystem::path documentRoot(const std::filesystem::path& folder) const;
	// URL path of `path` below `root` for the local.example host; "." for
	// the root itself, so "http://local.example/<it>/" stays a valid base.
	std::wstring rootUrlPathW(const std::filesystem::path& path, const std::filesystem::path& root) const;
	std::string rootUrlPath(const std::filesystem::path& path, const std::filesystem::path& root) const;
	std::filesystem::path assetsPath() const;
};
//------------------------------------------------------------------------
