#pragma once

#include <string>

//------------------------------------------------------------------------
// Shared URI-classification policy for [WebView] OfflineMode. Both
// backends (WebView2 on Windows, Qt Web Engine on Linux) call IsLocalUri
// to decide whether a request may proceed while offline mode is active,
// so the two platforms block identically by construction. Malformed URIs
// fail closed (classified non-local).
bool IsLocalUri(const std::wstring& uri);
bool IsLocalUri(const std::string& uri);
//------------------------------------------------------------------------

#include <filesystem>
#include <optional>
#include <string_view>

//------------------------------------------------------------------------
// JS->host bridge policy, shared by both backends.
//
// Every document can post messages to the host: the plugin's own loader
// pages, but also the HTML file being viewed and anything a document
// injects into a loader page. Commands that reach the file system or the
// shell are therefore granted per view: the processor that opened the view
// declares the ones its loader needs (ProcessorInterface::hostCommands),
// and they are honoured only from a loader document (NavigateToString or
// the oversized-loader host), never from a document served from the
// viewed folder. Unknown commands are refused.
namespace HostCommand
{
enum : unsigned
{
	None           = 0,
	ReadFile       = 1u << 0, // CMD_READFILE: Markdown/RST cross-file navigation
	ShellMenu      = 1u << 1, // CMD_MENU: directory view right-click
	SaveAttachment = 1u << 2, // CMD_SAVE: EML attachment save
};
}

// The grant a command needs: HostCommand::None for the harmless ones
// (keys, zoom, charset detection), a HostCommand bit for the privileged
// ones; nullopt for a command the host does not know.
std::optional<unsigned> RequiredHostGrant(std::wstring_view command);

// A document the plugin generated itself: an embedded string
// (about:blank, data:) or an oversized loader on lister.example.
bool IsLoaderDocumentUri(std::wstring_view sourceUri);

// The grant half of the check, for a backend that cannot tell which
// document sent a message (the Qt Web Engine ev://_cmd bridge).
bool IsHostCommandGranted(std::wstring_view command, unsigned granted);
// Grant and sender: what the WebView2 bridge checks.
bool IsHostCommandAllowed(std::wstring_view command, std::wstring_view sourceUri, unsigned granted);

// Strict number parsing for bridge arguments: the whole text must be the
// number (no exceptions, unlike std::stoi/std::stod).
std::optional<int> ParseBridgeInt(std::wstring_view text);
std::optional<double> ParseBridgeDouble(std::wstring_view text);

// A charset label as the detection glue and the Encoding menu use them:
// 1-40 characters of [A-Za-z0-9._:-], so a tag is safe to splice into a
// quoted script argument.
bool IsCharsetLabel(std::wstring_view tag);

// True when `candidate` names an entry directly inside `dir` (no "." or
// "..", no other folder, compared case-insensitively on Windows).
bool IsDirectChildOf(const std::filesystem::path& dir, const std::filesystem::path& candidate);
//------------------------------------------------------------------------

#include <filesystem>
#include <optional>

//------------------------------------------------------------------------
// Joins a decoded, page-supplied relative path to a served folder. Fails
// (nullopt) for anything that could leave the folder or name something
// other than a file below it: a ".." segment, an absolute path, a drive
// or UNC prefix, or (on Windows) a ':' (drive letters, NTFS streams).
// Engines already remove dot segments from URLs, so legitimate requests
// never contain "..".
std::optional<std::filesystem::path> ResolveBelowFolder(const std::filesystem::path& folder,
                                                        const std::wstring& relative);
// The same for a narrow (on Linux: UTF-8, used byte for byte) path.
std::optional<std::filesystem::path> ResolveBelowFolder(const std::filesystem::path& folder,
                                                        const std::string& relative);
//------------------------------------------------------------------------

#include <string>
#include <string_view>

//------------------------------------------------------------------------
// Escaping for text the host splices into loader templates. File and
// folder names come from the disk and can contain any of & < > " ' `
// (all legal on Linux, most of them on Windows and on SMB shares).

// For HTML text and double- or single-quoted attribute values.
std::wstring HtmlEscape(std::wstring_view text);
// A complete double-quoted JavaScript string literal (quotes included)
// that is also safe inside an inline <script> element.
std::wstring JsStringLiteral(std::wstring_view text);
//------------------------------------------------------------------------

#include <string>

//------------------------------------------------------------------------
// [WebView] OfflineMode, engine level. The WebResourceRequested filter
// sees ordinary requests only: not DNS prefetch and preconnect, not
// WebSocket handshakes, not WebRTC/STUN traffic. These switches, added
// to the browser arguments when OfflineMode is on, make the engine fail
// all of them before they reach the network: every host name resolves
// to nothing, everything that would use a proxy goes to a closed local
// port, and WebRTC may not send UDP outside that proxy. The plugin's
// virtual hosts and custom schemes are served inside the engine and are
// not affected.
std::wstring OfflineBrowserArguments();
//------------------------------------------------------------------------

#include <string>

//------------------------------------------------------------------------
// Internet shortcuts (.url). The target comes from a file that may have
// been downloaded, and the viewer opens it as soon as the file is
// selected, so only two kinds are followed:
//   - file: URLs naming a local absolute path (returned decoded, UTF-8);
//     file://host/... and file:////host/... are refused, because opening
//     a UNC path makes Windows connect to that host (SMB/WebDAV) and
//     send the user's NTLM credentials;
//   - http: and https: URLs, navigated as before (OfflineMode applies).
// Everything else (javascript:, other protocol handlers, bare paths) is
// refused.
enum class ShortcutTarget { LocalFile, Web, Refused };
ShortcutTarget ClassifyShortcutUrl(const std::string& url, std::string& localPath);
//------------------------------------------------------------------------


//------------------------------------------------------------------------
// True for a file name Windows maps to a device whatever folder it is in:
// CON, PRN, AUX, NUL, COM0-COM9, LPT0-LPT9 (and COM/LPT with a
// superscript digit), also with an extension or trailing spaces
// ("nul.txt", "COM1 .log"). Writing an attachment of that name would
// write to the device, not to a file.
bool IsReservedDeviceName(std::wstring_view name);
//------------------------------------------------------------------------

//------------------------------------------------------------------------
// The WebView2 user data folder for [WebView] UserDir, already expanded:
// the plugin's folder when it is empty, and relative to the plugin's
// folder when it is relative. Never relative itself: WebView2 and the
// cleanup at exit would resolve it against the current directory, which
// Total Commander keeps on the panel's folder.
std::filesystem::path BrowserUserDataFolder(const std::wstring& expandedUserDir,
                                            const std::filesystem::path& pluginDir);
//------------------------------------------------------------------------
