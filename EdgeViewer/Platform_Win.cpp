#include "Platform.h"
#include "Globals.h"

#include <windows.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <string>
#include <format>
#include <regex>
#include <vector>

//------------------------------------------------------------------------
// Windows implementation of the platform helpers declared in Platform.h.
// This file is the only TU that pulls in <windows.h> + <shlwapi> for
// the filesystem/environment helpers; everything else talks to the
// platform-agnostic Platform.h surface.
std::wstring GetModulePath()	// keep backslash at the end
{
	// The plugin may be installed below a long path: grow until it fits.
	std::wstring path(MAX_PATH, L'\0');
	for (;;)
	{
		const DWORD n = GetModuleFileNameW(gs_PluginInstance, path.data(), static_cast<DWORD>(path.size()));
		if (n == 0)
			return L"";
		if (n < path.size())
		{
			path.resize(n);
			break;
		}
		if (path.size() >= 32768)
			return L"";
		path.resize(path.size() * 2);
	}
	return path.substr(0, path.rfind(L'\\') + 1);
}
//------------------------------------------------------------------------
// Paths of this length and more need the \\?\ prefix: MAX_PATH less the
// 8.3 file name a directory must still be able to hold (CreateDirectory's
// limit is MAX_PATH - 12).
constexpr size_t kLongPathLimit = MAX_PATH - 12;

fs::path ForFileApi(const fs::path& path)
{
	const std::wstring& in = path.native();
	if (in.starts_with(L"\\\\?\\") || in.starts_with(L"\\\\.\\"))
		return path;
	// GetFullPathNameW does what the prefix turns off: it makes the path
	// absolute, turns / into \, resolves . and .. and trims trailing dots
	// and spaces. It is a string operation and takes any length.
	std::wstring full(in.size() + MAX_PATH, L'\0');
	DWORD n = GetFullPathNameW(in.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
	if (n >= full.size())
	{
		full.resize(n);
		n = GetFullPathNameW(in.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
	}
	if (n == 0 || n >= full.size())
		return path;
	full.resize(n);
	return ExtendedLengthForm(full, kLongPathLimit);
}
//------------------------------------------------------------------------
bool NeedsHostSideServing(const fs::path& path)
{
	// The virtual-host folder mapping is served by the browser process,
	// which cannot read UNC shares with the user's session (see
	// GetPhysicalPath) nor be relied on for paths beyond MAX_PATH.
	return IsNetworkPath(path) || path.native().size() >= kLongPathLimit;
}
//------------------------------------------------------------------------
// resolve links to make sure we have the actual target location
// return the original path in case of errors
std::wstring GetPhysicalPathForLink(const fs::path& path)
{
	HANDLE hFile = CreateFileW(ForFileApi(path).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		                       nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);

	if (hFile == INVALID_HANDLE_VALUE)
		return path.wstring();

	// The final path can be longer than MAX_PATH; the call reports the size
	// it needs when the buffer is too small.
	auto finalPath = [hFile](DWORD flags) -> std::wstring
	{
		std::wstring buffer(MAX_PATH, L'\0');
		DWORD n = GetFinalPathNameByHandleW(hFile, buffer.data(), static_cast<DWORD>(buffer.size()), flags);
		if (n >= buffer.size())
		{
			buffer.resize(n);
			n = GetFinalPathNameByHandleW(hFile, buffer.data(), static_cast<DWORD>(buffer.size()), flags);
		}
		if (n == 0 || n >= buffer.size())
			return {};
		buffer.resize(n);
		return buffer;
	};
	std::wstring result = finalPath(FILE_NAME_NORMALIZED);
	if (result.empty())
		result = finalPath(FILE_NAME_OPENED);

	CloseHandle(hFile);

	if (result.empty())
		return path.wstring();

	return result;
}
//------------------------------------------------------------------------
// Network shares come back from GetPhysicalPathForLink as \\?\UNC\... and,
// after prefix stripping, as plain \\server\share\... — both start with a
// double backslash. The extended-length local form \\?\C:\... is stripped
// first so it is never misclassified as a network path (production callers
// pass post-normalization paths, but keep this robust anyway).
bool IsNetworkPath(const fs::path& path)
{
	std::wstring s = path.wstring();
	if (s.starts_with(L"\\\\?\\UNC\\"))
		return true;
	if (s.starts_with(L"\\\\?\\"))
		s = s.substr(4);                            // \\?\C:\... -> C:\...
	return s.starts_with(L"\\\\");
}
//------------------------------------------------------------------------
fs::path NewTempFolder()
{
    // A version 4 GUID comes from the system's cryptographic random number
    // generator. CreateDirectoryW fails on an existing folder, so a folder
    // planted under a guessed name is never used.
    GUID g{};
    wchar_t tempPath[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH + 1, tempPath);
    if (n == 0 || n > MAX_PATH || FAILED(CoCreateGuid(&g)))
        return {};
    const auto name = std::format(L"EdgeViewer-{:08x}{:04x}{:04x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}{:02x}",
        g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
        g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    const fs::path folder = fs::path(tempPath) / name;
    if (!CreateDirectoryW(folder.c_str(), nullptr))
        return {};
    gs_tempFiles.push_back(folder.wstring());
    return folder;
}
//------------------------------------------------------------------------
std::wstring GenTempFile(const fs::path& path, const std::wstring& ext)
{
    // GetTempPathW returns at most MAX_PATH + 1 characters; GetTempFileNameW
    // writes at most MAX_PATH. Only the source can be long.
    wchar_t tempPath[MAX_PATH + 1], tempFile[MAX_PATH];
    if (!GetTempPathW(MAX_PATH + 1, tempPath) || !GetTempFileNameW(tempPath, L"UNC", 0, tempFile))
        return L"";
    std::wstring target = std::wstring(tempFile) + ext;
    gs_tempFiles.push_back(tempFile);
    gs_tempFiles.push_back(target);

    return CopyFileW(ForFileApi(path).c_str(), target.c_str(), FALSE) ? target : L"";
}
//------------------------------------------------------------------------
// Resolve symlinks/junctions, then normalize the result for rendering.
std::wstring GetPhysicalPath(const fs::path& path)
{
	std::wstring realPath = GetPhysicalPathForLink(path);

	if (!fs::path(realPath).is_absolute())
		realPath = fs::absolute(realPath).wstring();

	const std::wstring uncPrefix = L"\\\\?\\UNC\\";
	const std::wstring extendedPrefix = L"\\\\?\\";

	// Stripped prefixes reveal the real location: \\server\share\... for
	// UNC files, plain drive paths for local ones. UNC files are NOT copied
	// to temp anymore: they are served in place through the host-side evh://
	// scheme (see IsNetworkPath + the processors), which reads the bytes in
	// the plugin's own process (the renderer has no share credentials and
	// the local.example virtual host cannot map a UNC folder).
	if (realPath.starts_with(uncPrefix))
		return L"\\\\" + realPath.substr(uncPrefix.length());

    return realPath.starts_with(extendedPrefix) ? realPath.substr(extendedPrefix.length()) : realPath;
}
//------------------------------------------------------------------------
namespace
{
// Case-insensitive replace of every occurrence of `from` with `to`.
void replaceAllCaseInsensitive(std::wstring& s, const std::wstring& from, const std::wstring& to)
{
    if (from.empty())
        return;
    size_t pos = 0;
    while (true)
    {
        size_t found = std::wstring::npos;
        for (size_t i = pos; i + from.size() <= s.size(); ++i)
        {
            bool match = true;
            for (size_t j = 0; j < from.size(); ++j)
            {
                if (towlower(s[i + j]) != towlower(from[j]))
                {
                    match = false;
                    break;
                }
            }
            if (match)
            {
                found = i;
                break;
            }
        }
        if (found == std::wstring::npos)
            break;
        s.replace(found, from.size(), to);
        pos = found + to.size();
    }
}
}
//------------------------------------------------------------------------
std::wstring ExpandEnv(const std::wstring& path)
{
    const std::wstring pluginDir = GetModulePath();

    // Resolve the configured UserDir (with its own %PluginDir% + real env
    // expansion, but NOT %UserDir%, so self-reference can't recurse).
    std::wstring userDirRaw = to_utf16(GlobalSettings()["WebView"]["UserDir"]);
    if (userDirRaw.empty())
        userDirRaw = pluginDir;
    std::wstring userDirExpanded = userDirRaw;
    // Resolve %PluginDir% inside UserDir first (UserDir may itself be
    // %PluginDir%\\...). Bounded for the same self-reference safety as
    // above.
    for (int pass = 0; pass < 4; ++pass)
    {
        std::wstring prev = userDirExpanded;
        replaceAllCaseInsensitive(userDirExpanded, L"%PluginDir%", pluginDir);
        if (userDirExpanded == prev)
            break;
    }
    {
        DWORD needed = ExpandEnvironmentStrings(userDirExpanded.c_str(), nullptr, 0);
        if (needed > 0)
        {
            std::vector<wchar_t> buf(needed);
            if (ExpandEnvironmentStrings(userDirExpanded.c_str(), buf.data(), needed) > 0)
                userDirExpanded = buf.data();
        }
    }
    if (userDirExpanded.empty())
        userDirExpanded = pluginDir;

    // Expand pseudo-vars in the requested value. Up to 4 passes so that
    // chained references (A -> B -> C -> D -> %PluginDir%) fully resolve;
    // the loop stops early as soon as a pass makes no change, which is
    // what keeps a self-referential value (UserDir=%UserDir%) from looping
    // forever instead of hanging.
    std::wstring out = path;
    for (int pass = 0; pass < 4; ++pass)
    {
        std::wstring prev = out;
        replaceAllCaseInsensitive(out, L"%PluginDir%", pluginDir);
        replaceAllCaseInsensitive(out, L"%UserDir%", userDirExpanded);
        if (out == prev)
            break;
    }
    // Real environment variables (%ENV%).
    DWORD needed = ExpandEnvironmentStrings(out.c_str(), nullptr, 0);
    if (needed > 0)
    {
        std::vector<wchar_t> buf(needed);
        if (ExpandEnvironmentStrings(out.c_str(), buf.data(), needed) > 0)
            out = buf.data();
    }
    return out;
}
//------------------------------------------------------------------------
// Native folder picker for the attachment-save flow. `parentWindow` is
// the owner HWND (the lister window) so the dialog is modal to TC, or
// nullptr for a toplevel dialog. `defaultFolder` is the initially
// selected directory (empty = no default, the OS/session location).
// Returns the chosen folder with a trailing backslash, or empty string
// if the user cancels.
std::wstring PickFolder(const void* parentWindow, const std::wstring& defaultFolder)
{
	// The old SHBrowseForFolder + BFFM_SETSELECTIONW approach could not
	// reliably preselect the requested folder (it often opened on the
	// OS/user default location), so use the modern IFileOpenDialog which
	// honors SetFolder() for the initial view.
	HRESULT coInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	// Only uninitialize if THIS call actually initialized COM; S_FALSE
	// means it was already initialized elsewhere on this thread.
	const bool ownsCoInit = (coInit == S_OK);

	wil::com_ptr<IFileDialog> dialog;
	HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
	                              IID_PPV_ARGS(&dialog));
	if (SUCCEEDED(hr))
	{
		// Folder picker that only accepts real filesystem folders.
		hr = dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
		if (SUCCEEDED(hr))
		{
			HWND owner = parentWindow
				? static_cast<HWND>(const_cast<void*>(parentWindow)) : nullptr;

			if (!defaultFolder.empty())
			{
				// Resolve to an absolute path (the picker's folder is the
				// directory of the opened EML, so it always exists) and
				// open the dialog pointed at it. SetFolder is the reliable
				// initial-location API on the modern dialog.
				std::wstring expanded = ExpandEnv(defaultFolder);
				const fs::path full = ForFileApi(expanded);
				wil::com_ptr<IShellItem> item;
				if (SUCCEEDED(SHCreateItemFromParsingName(full.c_str(), nullptr, IID_PPV_ARGS(&item))))
					dialog->SetFolder(item.get());
			}

			// Show(owner) makes the dialog modal to the lister (or a
			// toplevel dialog when there is no parent).
			if (dialog->Show(owner) == S_OK)
			{
				wil::com_ptr<IShellItem> result;
				if (SUCCEEDED(dialog->GetResult(&result)))
				{
					wil::unique_cotaskmem_string path;
					if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH, &path)))
					{
						std::wstring folder(path.get());
						if (!folder.empty() && folder.back() != L'\\')
							folder += L'\\';
						if (ownsCoInit) CoUninitialize();
						return folder;
					}
				}
			}
		}
	}

	if (ownsCoInit) CoUninitialize();
	return L"";
}
//------------------------------------------------------------------------
