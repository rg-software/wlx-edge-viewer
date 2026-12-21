#include "OtherProcessor.h"
#include "../Globals.h"
#include <format>
#include <filesystem>
//------------------------------------------------------------------------
namespace { OtherProcessor other; }
//------------------------------------------------------------------------
bool OtherProcessor::InitPath(const std::filesystem::path& path)
{
	mPath = GetPhysicalPath(path);
	if (!std::filesystem::exists(ForFileApi(mPath)))
		return false;
	if (!std::filesystem::is_regular_file(ForFileApi(mPath)))
		return false;
	return isType(path.extension(), "Other");
}
//------------------------------------------------------------------------
void OtherProcessor::OpenIn(IWebView& webView) const
{
	if (!std::filesystem::exists(ForFileApi(mPath)) || !std::filesystem::is_regular_file(ForFileApi(mPath)))
		return;
	const auto root = documentRoot(mPath.parent_path());
	mapDomains(webView, root);

	// Network shares cannot be served through the local.example virtual host
	// (local folders only); route them through the host-side evh:// scheme
	// whose WebResourceRequested handler reads the share in the plugin process
	// (issue #77). Linux needs no special case -- ev:// always reads host-side.
	auto urlNoHost = rootUrlPath(mPath, root);

#ifdef _WIN32
	const std::wstring scheme = NeedsHostSideServing(mPath)
		? L"evh://local.example/" : L"http://local.example/";
#else
	const std::wstring scheme = L"http://local.example/";
#endif
	auto urlFull = std::format(L"{}{}", scheme, to_utf16(urlNoHost));
	webView.Navigate(urlFull.c_str());
}
//------------------------------------------------------------------------
