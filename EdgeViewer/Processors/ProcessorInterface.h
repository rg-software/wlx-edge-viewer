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
	std::filesystem::path assetsPath() const;
};
//------------------------------------------------------------------------
