#pragma once

#include <filesystem>

#include "ProcessorInterface.h"
#include <string>
#include <regex>

#ifdef _WIN32
#include <windows.h>
#include <gdiplus.h>
#endif

// Directory:
// Preview thumbnails (generate HTML with thumbnails, then navigate to it)
// note this module does not support UNC paths (like \\localhost\c$\dir)
//------------------------------------------------------------------------
class DirProcessor : public ProcessorInterface
{
public:
	virtual bool InitPath(const std::filesystem::path& path);
	virtual void OpenIn(IWebView& webView) const;
	// Right-clicking a thumbnail opens the shell menu of that entry.
	unsigned hostCommands() const override { return HostCommand::ShellMenu; }

	std::filesystem::path stripTwodots(const std::filesystem::path& path) const;
	std::wregex extensionsToMaskRegex(const std::string& exts) const;

private:
	std::filesystem::path mPath;

	std::wstring genBody(const std::filesystem::path& path) const;

#ifdef _WIN32
	// GDI+/shell thumbnail generation lives in DirProcessor_Win.cpp.
	mutable ULONG_PTR mGdiplusToken;
	mutable CLSID mPngClsid;
	int initGenDirThumbnails() const;
	void shutdownGenDirThumbnails() const;
	std::wstring genDirThumbnail(const std::filesystem::path& folderPath, int thumbSize) const;
	static int getEncoderClsid(const WCHAR* format, CLSID* pClsid);
	static std::wstring toBase64(const BYTE* data, DWORD dataSize);
#endif
};
//------------------------------------------------------------------------
