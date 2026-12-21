#include "WebPolicy.h"

#include <cctype>
#include <string_view>

//------------------------------------------------------------------------
// Local = never leaves the machine:
//   - about:/data:/blob:  engine-internal pages and inline payloads
//     (NavigateToString documents, base64-embedded EML/MHT resources,
//     script-created blob workers);
//   - ev:/evh:            the Linux backend's custom scheme and the
//     Windows WebView2 custom scheme, including the ev://_close and
//     ev://_cmd JS->host bridges and the evh://local.example host-side
//     file serving (UNC shares, ForcedHtmlExt);
//   - http(s)://assets.example and http(s)://local.example — the fixed
//     virtual hosts registered by ProcessorInterface::mapDomains;
//   - http(s)://lister.example — WebView2Backend's virtual host for
//     oversized (past NavigateToString's 2 MB cap) loader HTML served
//     from a temp file (see WebView2Backend.cpp).
// Everything else (remote http/https authorities, file:, ftp:, ws:, ...)
// is non-local; URIs without a parsable scheme fail closed.
//
// Only ASCII delimiters are inspected and compared against ASCII
// literals, so the narrow overload is authoritative and the wide one is
// a byte-widening of it (scheme/authority characters are ASCII by
// definition; other characters cannot affect the parse).
namespace
{
std::string asciiLower(std::string s)
{
	for (auto& c : s)
		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
	return s;
}
}
//------------------------------------------------------------------------
bool IsLocalUri(const std::string& uri)
{
	// scheme = leading run up to ':' (URI schemes are "ALPHA *( ALPHA /
	// DIGIT / + / - / . )" and case-insensitive)
	const auto colon = uri.find(':');
	if (colon == std::string::npos || colon == 0)
		return false;
	for (size_t i = 0; i < colon; ++i)
	{
		const char c = uri[i];
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
			(i > 0 && ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'));
		if (!ok)
			return false;
	}

	const auto scheme = asciiLower(uri.substr(0, colon));
	if (scheme == "about" || scheme == "data" || scheme == "blob" ||
	    scheme == "ev" || scheme == "evh")
		return true;
	if (scheme != "http" && scheme != "https")
		return false;

	// authority = between "://" and the first '/', '?' or '#'
	if (uri.size() < colon + 3 || uri[colon + 1] != '/' || uri[colon + 2] != '/')
		return false;
	const auto start = colon + 3;
	const auto end = uri.find_first_of("/?#", start);
	auto host = asciiLower(uri.substr(start, end == std::string::npos ? std::string::npos : end - start));

	// Be lenient about an explicit default port ("host:80")
	const auto portPos = host.find(':');
	if (portPos != std::string::npos)
		host.resize(portPos);

	return host == "assets.example" || host == "local.example" || host == "lister.example";
}
//------------------------------------------------------------------------
bool IsLocalUri(const std::wstring& uri)
{
	std::string narrow;
	narrow.reserve(uri.size());
	for (wchar_t c : uri)
		narrow.push_back(static_cast<char>(c));
	return IsLocalUri(narrow);
}
//------------------------------------------------------------------------
std::optional<unsigned> RequiredHostGrant(std::wstring_view command)
{
	if (command == L"CMD_KEY" || command == L"CMD_TAB" || command == L"CMD_ZOOM" ||
	    command == L"CMD_AUTO_ENCODING" || command == L"CMD_AUTO_ENCODING_REPORT" ||
	    command == L"CMD_ENCODING_APPLY_FAILED")
		return HostCommand::None;
	if (command == L"CMD_READFILE")
		return HostCommand::ReadFile;
	if (command == L"CMD_MENU")
		return HostCommand::ShellMenu;
	if (command == L"CMD_SAVE")
		return HostCommand::SaveAttachment;
	return std::nullopt;
}
//------------------------------------------------------------------------
bool IsLoaderDocumentUri(std::wstring_view sourceUri)
{
	std::string lower;
	lower.reserve(sourceUri.size());
	for (wchar_t c : sourceUri)
	{
		if (c > 0x7F)
			return false;
		lower.push_back(static_cast<char>(c >= L'A' && c <= L'Z' ? c - L'A' + L'a' : c));
	}
	if (lower == "about:blank" || lower.starts_with("data:"))
		return true;
	// http(s)://lister.example/<temp loader>; the host must match exactly
	for (const std::string_view prefix : { "http://lister.example/", "https://lister.example/" })
		if (lower.starts_with(prefix))
			return true;
	return false;
}
//------------------------------------------------------------------------
bool IsHostCommandGranted(std::wstring_view command, unsigned granted)
{
	const auto need = RequiredHostGrant(command);
	return need && (granted & *need) == *need;
}
//------------------------------------------------------------------------
bool IsHostCommandAllowed(std::wstring_view command, std::wstring_view sourceUri, unsigned granted)
{
	const auto need = RequiredHostGrant(command);
	if (!need)
		return false;
	if (*need == HostCommand::None)
		return true;
	return (granted & *need) == *need && IsLoaderDocumentUri(sourceUri);
}
//------------------------------------------------------------------------
std::optional<int> ParseBridgeInt(std::wstring_view text)
{
	if (text.empty() || text.size() > 9)
		return std::nullopt;
	int value = 0;
	for (wchar_t c : text)
	{
		if (c < L'0' || c > L'9')
			return std::nullopt;
		value = value * 10 + (c - L'0');
	}
	return value;
}
//------------------------------------------------------------------------
std::optional<double> ParseBridgeDouble(std::wstring_view text)
{
	// [digits][.digits], at least one digit; no sign, exponent or locale.
	if (text.empty() || text.size() > 32)
		return std::nullopt;
	double value = 0.0, scale = 1.0;
	bool dot = false, digit = false;
	for (wchar_t c : text)
	{
		if (c == L'.' && !dot)
		{
			dot = true;
			continue;
		}
		if (c < L'0' || c > L'9')
			return std::nullopt;
		digit = true;
		if (dot)
		{
			scale /= 10.0;
			value += (c - L'0') * scale;
		}
		else
			value = value * 10.0 + (c - L'0');
	}
	if (!digit)
		return std::nullopt;
	return value;
}
//------------------------------------------------------------------------
bool IsCharsetLabel(std::wstring_view tag)
{
	if (tag.empty() || tag.size() > 40)
		return false;
	for (wchar_t c : tag)
	{
		const bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
			c == L'-' || c == L'_' || c == L'.' || c == L':';
		if (!ok)
			return false;
	}
	return true;
}
//------------------------------------------------------------------------
bool IsDirectChildOf(const std::filesystem::path& dir, const std::filesystem::path& candidate)
{
	for (const auto& part : candidate)
		if (part == L"." || part == L"..")
			return false;
	const auto name = candidate.filename();
	const auto parent = candidate.parent_path();
	if (dir.empty() || name.empty() || parent.empty())
		return false;
	auto fold = [](const std::filesystem::path& p)
	{
		std::wstring s = p.wstring();
		for (auto& c : s)
		{
#ifdef _WIN32
			if (c == L'/')
				c = L'\\';
			if (c >= L'A' && c <= L'Z')
				c = static_cast<wchar_t>(c - L'A' + L'a');
#endif
		}
		while (s.size() > 1 && (s.back() == L'\\' || s.back() == L'/'))
			s.pop_back();
		return s;
	};
	return fold(parent) == fold(dir);
}
//------------------------------------------------------------------------
namespace
{
template <typename Char>
std::optional<std::filesystem::path> ResolveBelow(const std::filesystem::path& folder,
                                                  const std::basic_string<Char>& relative)
{
	if (folder.empty())
		return std::nullopt;
	std::filesystem::path result = folder;
	std::basic_string<Char> part;
	auto flush = [&]() -> bool
	{
		if (part.size() == 2 && part[0] == Char('.') && part[1] == Char('.'))
			return false;
		if (!part.empty() && !(part.size() == 1 && part[0] == Char('.')))
			result /= std::filesystem::path(part);
		part.clear();
		return true;
	};
	for (Char c : relative)
	{
		if (c == Char(0))
			return std::nullopt;
#ifdef _WIN32
		// drive letters and NTFS streams; a legal file name character elsewhere
		if (c == Char(':'))
			return std::nullopt;
#endif
		if (c == Char('/') || c == Char('\\'))
		{
			if (!flush())
				return std::nullopt;
		}
		else
			part += c;
	}
	if (!flush())
		return std::nullopt;
	return result;
}
}
//------------------------------------------------------------------------
std::optional<std::filesystem::path> ResolveBelowFolder(const std::filesystem::path& folder,
                                                        const std::wstring& relative)
{
	return ResolveBelow(folder, relative);
}
//------------------------------------------------------------------------
std::optional<std::filesystem::path> ResolveBelowFolder(const std::filesystem::path& folder,
                                                        const std::string& relative)
{
	return ResolveBelow(folder, relative);
}
//------------------------------------------------------------------------
std::wstring HtmlEscape(std::wstring_view text)
{
	std::wstring out;
	out.reserve(text.size());
	for (wchar_t c : text)
	{
		switch (c)
		{
		case L'&': out += L"&amp;"; break;
		case L'<': out += L"&lt;"; break;
		case L'>': out += L"&gt;"; break;
		case L'"': out += L"&quot;"; break;
		case L'\'': out += L"&#39;"; break;
		case L'`': out += L"&#96;"; break;
		default: out += c;
		}
	}
	return out;
}
//------------------------------------------------------------------------
std::wstring JsStringLiteral(std::wstring_view text)
{
	static const wchar_t hex[] = L"0123456789abcdef";
	std::wstring out = L"\"";
	for (wchar_t c : text)
	{
		const unsigned u = static_cast<unsigned>(c);
		// Quotes, backslash, everything an HTML parser could act on, and the
		// line terminators JavaScript does not allow in a literal.
		if (u < 0x20 || c == L'"' || c == L'\'' || c == L'\\' || c == L'<' || c == L'>' || c == L'&' ||
		    c == L'`' || u == 0x2028 || u == 0x2029)
		{
			out += L"\\u";
			for (int shift = 12; shift >= 0; shift -= 4)
				out += hex[(u >> shift) & 0xF];
		}
		else
			out += c;
	}
	out += L'"';
	return out;
}
//------------------------------------------------------------------------
std::wstring OfflineBrowserArguments()
{
	return L"--host-resolver-rules=\"MAP * ~NOTFOUND\""
	       L" --proxy-server=\"127.0.0.1:9\" --proxy-bypass-list=\"<-loopback>\""
	       L" --force-webrtc-ip-handling-policy=disable_non_proxied_udp"
	       L" --webrtc-ip-handling-policy=disable_non_proxied_udp";
}
//------------------------------------------------------------------------
ShortcutTarget ClassifyShortcutUrl(const std::string& url, std::string& localPath)
{
	localPath.clear();
	const auto colon = url.find(':');
	if (colon == std::string::npos)
		return ShortcutTarget::Refused;
	const std::string scheme = asciiLower(url.substr(0, colon));
	if (scheme == "http" || scheme == "https")
		return url.compare(colon, 3, "://") == 0 ? ShortcutTarget::Web : ShortcutTarget::Refused;
	if (scheme != "file")
		return ShortcutTarget::Refused;

	// file:///C:/x, file:/C:/x, file:///home/x; anything with an authority
	// (file://host/x) or an empty one followed by a share (file:////host/x)
	// is a network path.
	std::string rest = url.substr(colon + 1);
	if (rest.starts_with("///"))
		rest.erase(0, 2);           // keep one '/'
	else if (rest.starts_with("//"))
		return ShortcutTarget::Refused;
	if (rest.starts_with("//"))
		return ShortcutTarget::Refused;

	std::string decoded;
	for (size_t i = 0; i < rest.size(); ++i)
	{
		char c = rest[i];
		if (c == '%')
		{
			auto hex = [](char h) -> int
			{
				if (h >= '0' && h <= '9') return h - '0';
				if (h >= 'a' && h <= 'f') return h - 'a' + 10;
				if (h >= 'A' && h <= 'F') return h - 'A' + 10;
				return -1;
			};
			if (i + 2 >= rest.size() || hex(rest[i + 1]) < 0 || hex(rest[i + 2]) < 0)
				return ShortcutTarget::Refused;
			c = static_cast<char>(hex(rest[i + 1]) * 16 + hex(rest[i + 2]));
			i += 2;
		}
		if (c == '\0')
			return ShortcutTarget::Refused;
		decoded += c;
	}
	if (decoded.find('?') != std::string::npos || decoded.find('#') != std::string::npos)
		decoded = decoded.substr(0, decoded.find_first_of("?#"));

#ifdef _WIN32
	// "/C:/x" -> "C:\x"; nothing else is a local absolute path.
	if (decoded.size() >= 4 && decoded[0] == '/' && std::isalpha(static_cast<unsigned char>(decoded[1])) &&
	    decoded[2] == ':' && (decoded[3] == '/' || decoded[3] == '\\'))
		decoded.erase(0, 1);
	else
		return ShortcutTarget::Refused;
	for (auto& c : decoded)
		if (c == '/')
			c = '\\';
#else
	if (decoded.empty() || decoded[0] != '/' || decoded.starts_with("//"))
		return ShortcutTarget::Refused;
#endif
	localPath = decoded;
	return ShortcutTarget::LocalFile;
}
//------------------------------------------------------------------------
bool IsReservedDeviceName(std::wstring_view name)
{
	std::wstring_view base = name.substr(0, name.find(L'.'));
	while (!base.empty() && base.back() == L' ')
		base.remove_suffix(1);
	std::wstring upper;
	for (wchar_t c : base)
		upper += (c >= L'a' && c <= L'z') ? static_cast<wchar_t>(c - L'a' + L'A') : c;
	if (upper == L"CON" || upper == L"PRN" || upper == L"AUX" || upper == L"NUL")
		return true;
	if (upper.size() != 4 || (upper.compare(0, 3, L"COM") != 0 && upper.compare(0, 3, L"LPT") != 0))
		return false;
	const wchar_t digit = upper[3];
	return (digit >= L'0' && digit <= L'9') || digit == L'\u00B9' || digit == L'\u00B2' || digit == L'\u00B3';
}
//------------------------------------------------------------------------
std::filesystem::path BrowserUserDataFolder(const std::wstring& expandedUserDir,
                                            const std::filesystem::path& pluginDir)
{
	if (expandedUserDir.find_first_not_of(L" \t") == std::wstring::npos)
		return pluginDir;
	const std::filesystem::path folder(expandedUserDir);
	return folder.is_absolute() ? folder : pluginDir / folder;
}
//------------------------------------------------------------------------
