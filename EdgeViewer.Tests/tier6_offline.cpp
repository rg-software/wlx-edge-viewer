#include "pch.h"
#include "WebPolicy.h"

//------------------------------------------------------------------------
// Tier 6: the [WebView] OfflineMode URI-classification policy shared by
// both backends (WebViewFactory's WebResourceRequested handler on
// Windows, QtWebEngineBackend's QWebEngineUrlRequestInterceptor on
// Linux). Pure function - no COM/Qt objects involved.

TEST_CASE("IsLocalUri allows engine-internal schemes", "[t6]")
{
	SECTION("about:") {
		REQUIRE(IsLocalUri(L"about:blank"));
	}
	SECTION("data:") {
		REQUIRE(IsLocalUri(L"data:text/html;base64,PGI+aGk8L2I+"));
	}
	SECTION("blob:") {
		REQUIRE(IsLocalUri(L"blob:https://example.org/9c3d"));
	}
	SECTION("ev: incl. the JS->host bridges") {
		REQUIRE(IsLocalUri(L"ev://assets.example/markdown/loader.html"));
		REQUIRE(IsLocalUri(L"ev://local.example/doc.md"));
		REQUIRE(IsLocalUri(L"ev://_close/42"));
		REQUIRE(IsLocalUri(L"ev://_cmd/7/CMD_ZOOM|1.5"));
	}
}

TEST_CASE("IsLocalUri allows the mapped virtual hosts only", "[t6]")
{
	SECTION("http(s) to assets.example / local.example") {
		REQUIRE(IsLocalUri(L"http://assets.example/html/github.css"));
		REQUIRE(IsLocalUri(L"https://local.example/sub/page.html"));
	}
	SECTION("case-insensitive") {
		REQUIRE(IsLocalUri(L"http://ASSETS.EXAMPLE/style.css"));
		REQUIRE(IsLocalUri(L"HTTP://LOCAL.EXAMPLE/style.css"));
	}
	SECTION("explicit default port is tolerated") {
		REQUIRE(IsLocalUri(L"http://assets.example:80/style.css"));
	}
	SECTION("other http(s) authorities are non-local") {
		REQUIRE_FALSE(IsLocalUri(L"http://html.example/page.html"));
		REQUIRE_FALSE(IsLocalUri(L"https://example.net/pic.png"));
		REQUIRE_FALSE(IsLocalUri(L"http://local.example.evil.tld/pic.png"));
	}
	SECTION("userinfo does not smuggle a local authority through") {
		REQUIRE_FALSE(IsLocalUri(L"http://user@assets.example/style.css"));
	}
}

TEST_CASE("IsLocalUri blocks remote and unknown schemes", "[t6]")
{
	SECTION("file / ftp / websocket") {
		REQUIRE_FALSE(IsLocalUri(L"file:///C:/Docs/page.html"));
		REQUIRE_FALSE(IsLocalUri(L"ftp://files.example.org/pub/x.zip"));
		REQUIRE_FALSE(IsLocalUri(L"ws://chat.example.com/socket"));
		REQUIRE_FALSE(IsLocalUri(L"wss://chat.example.com/socket"));
	}
	SECTION("unknown scheme fails closed") {
		REQUIRE_FALSE(IsLocalUri(L"gopher://old.example.org/x"));
	}
}

TEST_CASE("IsLocalUri fails closed on malformed input", "[t6]")
{
	REQUIRE_FALSE(IsLocalUri(L""));
	REQUIRE_FALSE(IsLocalUri(L"notauri"));
	REQUIRE_FALSE(IsLocalUri(L":noscheme"));
	REQUIRE_FALSE(IsLocalUri(L"http:no-slashes"));
	REQUIRE_FALSE(IsLocalUri(L"http:/single-slash.local.example"));
	REQUIRE_FALSE(IsLocalUri(L"1http://assets.example"));
}

TEST_CASE("IsLocalUri narrow and wide overloads agree", "[t6]")
{
	const std::string samples[] = {
		"http://assets.example/html/github.css",
		"https://example.net/pic.png",
		"ev://_close/42",
		"data:text/plain,x",
		"file:///etc/passwd",
		"",
	};
	for (const auto& s : samples)
	{
		std::wstring wide;
		wide.reserve(s.size());
		for (unsigned char c : s)
			wide.push_back(static_cast<wchar_t>(c));
		REQUIRE(IsLocalUri(s) == IsLocalUri(wide));
	}
}

//------------------------------------------------------------------------
// JS->host bridge policy (RequiredHostGrant / IsHostCommandAllowed): a
// document the plugin did not generate must never reach the file system
// or the shell, whatever the view grants.

TEST_CASE("Harmless bridge commands are allowed from any document", "[t6][bridge]")
{
	for (const wchar_t* cmd : { L"CMD_KEY", L"CMD_TAB", L"CMD_ZOOM", L"CMD_AUTO_ENCODING",
	                            L"CMD_AUTO_ENCODING_REPORT", L"CMD_ENCODING_APPLY_FAILED" })
	{
		REQUIRE(IsHostCommandAllowed(cmd, L"http://local.example/doc.html", HostCommand::None));
		REQUIRE(IsHostCommandAllowed(cmd, L"about:blank", HostCommand::None));
	}
}

TEST_CASE("Unknown bridge commands are refused", "[t6][bridge]")
{
	REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_EXEC", L"about:blank", ~0u));
	REQUIRE_FALSE(IsHostCommandAllowed(L"", L"about:blank", ~0u));
	REQUIRE_FALSE(IsHostCommandAllowed(L"cmd_readfile", L"about:blank", ~0u));
}

TEST_CASE("Privileged bridge commands need the view's grant", "[t6][bridge]")
{
	REQUIRE(IsHostCommandAllowed(L"CMD_READFILE", L"about:blank", HostCommand::ReadFile));
	REQUIRE(IsHostCommandAllowed(L"CMD_MENU", L"about:blank", HostCommand::ShellMenu));
	REQUIRE(IsHostCommandAllowed(L"CMD_SAVE", L"about:blank", HostCommand::SaveAttachment));

	REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_READFILE", L"about:blank", HostCommand::None));
	REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_READFILE", L"about:blank", HostCommand::ShellMenu));
	REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_MENU", L"about:blank", HostCommand::SaveAttachment));
	REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_SAVE", L"about:blank", HostCommand::ReadFile));

	REQUIRE(IsHostCommandGranted(L"CMD_SAVE", HostCommand::SaveAttachment));
	REQUIRE(IsHostCommandGranted(L"CMD_ZOOM", HostCommand::None));
	REQUIRE_FALSE(IsHostCommandGranted(L"CMD_SAVE", HostCommand::None));
	REQUIRE_FALSE(IsHostCommandGranted(L"CMD_UNKNOWN", ~0u));
}

TEST_CASE("Privileged bridge commands come only from loader documents", "[t6][bridge]")
{
	const unsigned all = HostCommand::ReadFile | HostCommand::ShellMenu | HostCommand::SaveAttachment;
	SECTION("loader documents") {
		REQUIRE(IsHostCommandAllowed(L"CMD_READFILE", L"about:blank", all));
		REQUIRE(IsHostCommandAllowed(L"CMD_READFILE", L"data:text/html;charset=utf-8,x", all));
		REQUIRE(IsHostCommandAllowed(L"CMD_READFILE", L"http://lister.example/evw1A2.tmp.html", all));
	}
	SECTION("documents served from the viewed folder or elsewhere") {
		REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_READFILE", L"http://local.example/Users/x/a.html", all));
		REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_MENU", L"evh://local.example/share/a.html", all));
		REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_SAVE", L"https://example.com/", all));
		REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_SAVE", L"http://lister.example.evil.example/", all));
		REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_SAVE", L"about:blankx", all));
		REQUIRE_FALSE(IsHostCommandAllowed(L"CMD_SAVE", L"", all));
	}
}

TEST_CASE("Bridge numbers are parsed strictly", "[t6][bridge]")
{
	REQUIRE(ParseBridgeInt(L"81") == 81);
	REQUIRE_FALSE(ParseBridgeInt(L""));
	REQUIRE_FALSE(ParseBridgeInt(L"x"));
	REQUIRE_FALSE(ParseBridgeInt(L"-1"));
	REQUIRE_FALSE(ParseBridgeInt(L"12a"));
	REQUIRE_FALSE(ParseBridgeInt(L"99999999999999"));
	REQUIRE(ParseBridgeDouble(L"1.5") == 1.5);
	REQUIRE(ParseBridgeDouble(L"2") == 2.0);
	REQUIRE(ParseBridgeDouble(L".25") == 0.25);
	REQUIRE_FALSE(ParseBridgeDouble(L"."));
	REQUIRE_FALSE(ParseBridgeDouble(L"1e9"));
	REQUIRE_FALSE(ParseBridgeDouble(L"1.2.3"));
	REQUIRE_FALSE(ParseBridgeDouble(L"NaN"));
}

TEST_CASE("Charset labels are plain tokens", "[t6][bridge]")
{
	REQUIRE(IsCharsetLabel(L"windows-1251"));
	REQUIRE(IsCharsetLabel(L"utf-16le"));
	REQUIRE(IsCharsetLabel(L"Shift_JIS"));
	REQUIRE_FALSE(IsCharsetLabel(L""));
	REQUIRE_FALSE(IsCharsetLabel(L"x');alert(1);('"));
	REQUIRE_FALSE(IsCharsetLabel(L"utf 8"));
}

TEST_CASE("Shell menu paths must be direct children of the viewed folder", "[t6][bridge]")
{
#ifdef _WIN32
	REQUIRE(IsDirectChildOf(L"C:\\Photos", L"C:\\Photos\\a.jpg"));
	REQUIRE(IsDirectChildOf(L"C:\\Photos\\", L"c:\\photos\\A.jpg"));
	REQUIRE(IsDirectChildOf(L"\\\\nas\\share\\x", L"\\\\nas\\share\\x\\b.png"));
	REQUIRE_FALSE(IsDirectChildOf(L"C:\\Photos", L"C:\\Photos\\sub\\a.jpg"));
	REQUIRE_FALSE(IsDirectChildOf(L"C:\\Photos", L"C:\\Photos\\..\\Windows"));
	REQUIRE_FALSE(IsDirectChildOf(L"C:\\Photos", L"\\\\attacker.example\\share\\x.exe"));
	REQUIRE_FALSE(IsDirectChildOf(L"C:\\Photos", L"C:\\Photos"));
	REQUIRE_FALSE(IsDirectChildOf(L"", L"C:\\Photos\\a.jpg"));
#else
	REQUIRE(IsDirectChildOf("/home/u/Photos", "/home/u/Photos/a.jpg"));
	REQUIRE(IsDirectChildOf("/home/u/Photos/", "/home/u/Photos/a.jpg"));
	REQUIRE_FALSE(IsDirectChildOf("/home/u/Photos", "/home/u/Photos/sub/a.jpg"));
	REQUIRE_FALSE(IsDirectChildOf("/home/u/Photos", "/home/u/Photos/../.ssh"));
	REQUIRE_FALSE(IsDirectChildOf("/home/u/Photos", "/home/u/Photos"));
	REQUIRE_FALSE(IsDirectChildOf("", "/home/u/Photos/a.jpg"));
#endif
}
