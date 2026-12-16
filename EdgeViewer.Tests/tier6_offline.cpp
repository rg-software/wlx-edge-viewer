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

//------------------------------------------------------------------------
// ResolveBelowFolder: the containment check behind the evh:// (Windows)
// and ev:// (Linux) file serving and the host-side CMD_READFILE read.

TEST_CASE("ResolveBelowFolder keeps requests inside the served folder", "[t6][containment]")
{
	const std::filesystem::path folder = std::filesystem::path(L"docs");
	SECTION("plain relative paths") {
		REQUIRE(ResolveBelowFolder(folder, L"a.md") == folder / L"a.md");
		REQUIRE(ResolveBelowFolder(folder, L"img/x.png") == folder / L"img" / L"x.png");
		REQUIRE(ResolveBelowFolder(folder, L"img\\x.png") == folder / L"img" / L"x.png");
		REQUIRE(ResolveBelowFolder(folder, L"./a.md") == folder / L"a.md");
	}
	SECTION("parent segments are refused") {
		REQUIRE_FALSE(ResolveBelowFolder(folder, L".."));
		REQUIRE_FALSE(ResolveBelowFolder(folder, L"../secret.txt"));
		REQUIRE_FALSE(ResolveBelowFolder(folder, L"img/../../secret.txt"));
		REQUIRE_FALSE(ResolveBelowFolder(folder, L"..\\..\\Windows\\win.ini"));
	}
	SECTION("absolute, drive, stream and UNC forms stay below the folder or fail") {
		REQUIRE(ResolveBelowFolder(folder, L"/etc/passwd") == folder / L"etc" / L"passwd");
		REQUIRE(ResolveBelowFolder(folder, L"//host/share/x") == folder / L"host" / L"share" / L"x");
#ifdef _WIN32
		REQUIRE_FALSE(ResolveBelowFolder(folder, L"C:/Windows/win.ini"));
		REQUIRE_FALSE(ResolveBelowFolder(folder, L"a.md:Zone.Identifier"));
#endif
	}
	SECTION("no folder, no file") {
		REQUIRE_FALSE(ResolveBelowFolder(std::filesystem::path(), L"a.md"));
	}
	SECTION("narrow (UTF-8) paths follow the same rules") {
		REQUIRE(ResolveBelowFolder(folder, std::string("img/x.png")) == folder / L"img" / L"x.png");
		REQUIRE_FALSE(ResolveBelowFolder(folder, std::string("img/../../x")));
#ifdef _WIN32
		REQUIRE_FALSE(ResolveBelowFolder(folder, std::string("C:x")));
#endif
	}
}

//------------------------------------------------------------------------
// Escaping of disk names spliced into the folder-view loader.

TEST_CASE("HtmlEscape neutralises markup in file names", "[t6][escape]")
{
	REQUIRE(HtmlEscape(L"plain.jpg") == L"plain.jpg");
	REQUIRE(HtmlEscape(L"a\"><img src=x onerror=alert(1)>.jpg") ==
	        L"a&quot;&gt;&lt;img src=x onerror=alert(1)&gt;.jpg");
	REQUIRE(HtmlEscape(L"Tom & Jerry's `x`.png") == L"Tom &amp; Jerry&#39;s &#96;x&#96;.png");
}

TEST_CASE("JsStringLiteral yields one inert string literal", "[t6][escape]")
{
	REQUIRE(JsStringLiteral(L"C:\\Photos") == L"\"C:\\u005cPhotos\"");
	REQUIRE(JsStringLiteral(L"a`${alert(1)}`") == L"\"a\\u0060${alert(1)}\\u0060\"");
	REQUIRE(JsStringLiteral(L"</script><script>") ==
	        L"\"\\u003c/script\\u003e\\u003cscript\\u003e\"");
	REQUIRE(JsStringLiteral(L"x\"y\n") == L"\"x\\u0022y\\u000a\"");
	REQUIRE(JsStringLiteral(L"\u0159\u2028") == L"\"\u0159\\u2028\"");
}

TEST_CASE("Offline browser arguments cover DNS, proxies and WebRTC", "[t6]")
{
	const auto args = OfflineBrowserArguments();
	REQUIRE(args.find(L"--host-resolver-rules=\"MAP * ~NOTFOUND\"") != std::wstring::npos);
	REQUIRE(args.find(L"--proxy-server=") != std::wstring::npos);
	REQUIRE(args.find(L"<-loopback>") != std::wstring::npos);
	REQUIRE(args.find(L"disable_non_proxied_udp") != std::wstring::npos);
}

//------------------------------------------------------------------------
// .url shortcut targets: only local files and web pages are followed.

TEST_CASE("Shortcut targets: web pages are followed, other schemes refused", "[t6][url]")
{
	std::string path;
	REQUIRE(ClassifyShortcutUrl("https://example.com/a", path) == ShortcutTarget::Web);
	REQUIRE(ClassifyShortcutUrl("HTTP://example.com/", path) == ShortcutTarget::Web);
	REQUIRE(ClassifyShortcutUrl("javascript:alert(1)", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("ms-settings:", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("http:x", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("\\\\host\\share\\x", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("", path) == ShortcutTarget::Refused);
}

TEST_CASE("Shortcut targets: file URLs must name a local path", "[t6][url]")
{
	std::string path;
	REQUIRE(ClassifyShortcutUrl("file://host/share/x.html", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("file:////host/share/x.html", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("file://///host/share/x.html", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("file:///%2F%2Fhost/share", path) == ShortcutTarget::Refused);
	REQUIRE(ClassifyShortcutUrl("file:///x%2", path) == ShortcutTarget::Refused);
#ifdef _WIN32
	REQUIRE(ClassifyShortcutUrl("file:///C:/Docs/a%20b.html", path) == ShortcutTarget::LocalFile);
	REQUIRE(path == "C:\\Docs\\a b.html");
	REQUIRE(ClassifyShortcutUrl("file:///home/x", path) == ShortcutTarget::Refused);
#else
	REQUIRE(ClassifyShortcutUrl("file:///home/u/a%20b.html#top", path) == ShortcutTarget::LocalFile);
	REQUIRE(path == "/home/u/a b.html");
#endif
}

TEST_CASE("Device names are recognised in any case and with an extension", "[t6][save]")
{
    for (const wchar_t* name : { L"CON", L"con.txt", L"Nul", L"aux.tar.gz", L"PRN ", L"COM1", L"com9.log",
                                 L"LPT0", L"COM1 .log", L"LPT\u00B9" })
        REQUIRE(IsReservedDeviceName(name));
    for (const wchar_t* name : { L"CONSOLE", L"icon.ico", L"COM10", L"LPT", L"COMA", L"report.con", L"", L"nul_" })
        REQUIRE_FALSE(IsReservedDeviceName(name));
}

TEST_CASE("Browser user data folder is never relative", "[t6][cleanup]")
{
	namespace fs = std::filesystem;
	const fs::path plugin = fs::temp_directory_path() / "plugin";
	REQUIRE(BrowserUserDataFolder(L"", plugin) == plugin);
	REQUIRE(BrowserUserDataFolder(L"  ", plugin) == plugin);
	REQUIRE(BrowserUserDataFolder(L"Profile", plugin) == plugin / "Profile");
	const fs::path absolute = fs::temp_directory_path() / "profile";
	REQUIRE(BrowserUserDataFolder(absolute.wstring(), plugin) == absolute);
}
