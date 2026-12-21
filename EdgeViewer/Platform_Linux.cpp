// Linux-only — compiled only when building with POSIX/glibc headers.
// Windows builds (EdgeViewer.vcxproj) do not include this TU.
#include "Platform.h"
#include "Globals.h"

#include <QFileDialog>
#include <QWidget>

#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

//------------------------------------------------------------------------
// GetModulePath: dladdr() on the address of a local function gives
// the path of the .so the function lives in. The plugin's plugin
// directory is the directory containing the .so.
std::wstring GetModulePath()
{
	Dl_info info;
	if (dladdr(reinterpret_cast<void*>(&GetModulePath), &info) && info.dli_fname)
	{
		std::filesystem::path p(info.dli_fname);
		return p.parent_path().wstring() + L"/";
	}
	// Fallback: $CWD/plugin.
	std::filesystem::path p = std::filesystem::current_path();
	return (p / L"plugin").wstring() + L"/";
}

//------------------------------------------------------------------------
// ExpandEnv: substitute $VAR and ${VAR} using std::getenv. Matches
// the Win32 ExpandEnvironmentStringsW semantics closely enough for the
// loader's purposes.
namespace
{
std::string expandOnce(const std::string& src, const std::string& pluginDir,
                      const std::string& userDirExpanded, bool allowUserDir)
{
	std::string out;
	out.reserve(src.size());
	for (size_t i = 0; i < src.size(); ++i)
	{
		if (src[i] != '$') { out += src[i]; continue; }

		size_t nameStart = i + 1;
		size_t nameEnd = nameStart;
		bool braced = (nameEnd < src.size() && src[nameEnd] == '{');
		if (braced) nameEnd++;
		while (nameEnd < src.size() &&
		       ((braced && src[nameEnd] != '}') ||
		        (!braced && (std::isalnum(static_cast<unsigned char>(src[nameEnd])) || src[nameEnd] == '_'))))
			++nameEnd;

		if (braced && nameEnd >= src.size())
		{
			out += src.substr(i);
			break;
		}
		if (braced) ++nameEnd; // skip closing '}'

		std::string name = src.substr(nameStart, nameEnd - nameStart - (braced ? 1 : 0));

		// Pseudo-environment variables (not provided by the OS).
		if (name == "PluginDir")
		{
			out += pluginDir;
			i = nameEnd - 1;
			continue;
		}
		if (name == "UserDir")
		{
			if (allowUserDir && !userDirExpanded.empty())
			{
				out += userDirExpanded;
				i = nameEnd - 1;
				continue;
			}
			// Self-reference (or disabled): leave the original token as-is.
			out += src.substr(i, nameEnd - i);
			i = nameEnd - 1;
			continue;
		}

		const char* val = std::getenv(name.c_str());
		if (val) out += val;
		i = nameEnd - 1;
	}
	return out;
}
}
//------------------------------------------------------------------------
std::wstring ExpandEnv(const std::wstring& path)
{
	std::string pluginDir = to_utf8(GetModulePath());
	// trim trailing slash for consistency? keep as-is (matches GetModulePath).

	std::string userDirRaw = GlobalSettings()["WebView"]["UserDir"];
	if (userDirRaw.empty())
		userDirRaw = pluginDir;

	// Expand UserDir itself: pseudo PluginDir + real env, but NOT UserDir
	// (so a self-referential UserDir=$UserDir can't recurse). A single
	// pass is enough here because UserDir only needs %PluginDir% resolved;
	// deeper chaining is handled by the bounded loop below.
	std::string userDirExpanded = expandOnce(userDirRaw, pluginDir, std::string(), false);
	if (userDirExpanded.empty())
		userDirExpanded = pluginDir;

	std::string out(path.begin(), path.end());
	// Up to 4 passes so chained references (A -> B -> C -> D -> $PluginDir)
	// fully resolve; stops early when a pass makes no change, which is what
	// keeps a self-referential value ($UserDir) from looping forever.
	for (int pass = 0; pass < 4; ++pass)
	{
		std::string prev = out;
		out = expandOnce(out, pluginDir, userDirExpanded, true);
		if (out == prev)
			break;
	}
	return std::wstring(out.begin(), out.end());
}

//------------------------------------------------------------------------
// GetPhysicalPathForLink: read /proc/self/fd (Linux equivalent of
// Windows GetFinalPathNameByHandle). For symlinks, follow them once.
std::wstring GetPhysicalPathForLink(const fs::path& path)
{
	std::error_code ec;
	auto real = std::filesystem::read_symlink(path, ec);
	if (!ec)
		return real.wstring();
	return path.wstring(); // not a symlink or unreadable — return as-is
}

//------------------------------------------------------------------------
// GetPhysicalPath: resolve symlinks, ensure absolute. Linux has no
// equivalent of `\\?\` long-path prefix or `\\?\UNC\` so the logic
// is simpler than the Win32 version.
std::wstring GetPhysicalPath(const fs::path& path)
{
	fs::path p = path;
	if (!p.is_absolute())
		p = std::filesystem::absolute(p);

	std::error_code ec;
	auto resolved = std::filesystem::weakly_canonical(p, ec);
	if (!ec)
		return resolved.wstring();

	return p.wstring();
}

//------------------------------------------------------------------------
// Linux has no UNC share namespace: SMB/NFS shares are mounted at local
// paths and the ev:// scheme handler reads every file in the plugin's own
// process, so no path ever needs special network routing. Always false.
bool IsNetworkPath(const fs::path&)
{
	return false;
}
//------------------------------------------------------------------------
// No MAX_PATH limit to work around on Linux.
fs::path ForFileApi(const fs::path& path)
{
	return path;
}
//------------------------------------------------------------------------
bool NeedsHostSideServing(const fs::path&)
{
	return false;
}

//------------------------------------------------------------------------
// GenTempFile: copy `path` to a temp file with the requested extension.
// Linux equivalent of the Win32 GetTempPathW + GetTempFileNameW path.
// Uses std::filesystem::temp_directory_path() (XDG_RUNTIME_DIR or
// TMPDIR, per task 4.1) and mkstemp-style unique suffix.
std::wstring GenTempFile(const fs::path& path, const std::wstring& ext)
{
	auto tmpDir = std::filesystem::temp_directory_path();

	// mkstemp wants the template writable; use a unique_path instead.
	std::error_code ec;
	auto unique = tmpDir / (std::filesystem::path)L"edXXXXXX.tmp";
	for (int i = 0; i < 10; ++i)
	{
		auto candidate = unique;
		auto s = candidate.string();
		int fd = mkstemp(const_cast<char*>(s.c_str()));
		if (fd < 0) continue;
		close(fd);
		candidate = s;
		if (ext.empty())
			candidate.replace_extension(); // .tmp -> ""
		else
			candidate.replace_extension(ext);
		std::filesystem::copy_file(path, candidate, ec);
		if (ec) continue;
		gs_tempFiles.push_back(candidate.wstring());
		return candidate.wstring();
	}
	return L""; // failure
}
//------------------------------------------------------------------------
// Native folder picker for the attachment-save flow. `parentWindow` is
// the parent widget (the lister container) used to anchor the dialog.
// `defaultFolder` is the initially selected directory (empty = no
// default, the OS/session location). Returns the chosen folder (no
// trailing slash), or empty string if the user cancels.
std::wstring PickFolder(const void* parentWindow, const std::wstring& defaultFolder)
{
	QWidget* parent = parentWindow ? static_cast<QWidget*>(const_cast<void*>(parentWindow)) : nullptr;
	QString initialDir = QString::fromUtf8(to_utf8(defaultFolder).c_str());
	QString dir = QFileDialog::getExistingDirectory(parent, QString(), initialDir, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
	if (dir.isEmpty())
		return L"";
	std::string utf8 = dir.toStdString();
	return to_utf16(utf8);
}
//------------------------------------------------------------------------
