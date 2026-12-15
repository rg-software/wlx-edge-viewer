#pragma once

#include "BaseFileProcessor.h"

//------------------------------------------------------------------------
class RstProcessor : public BaseFileProcessor
{
public:
	// In-viewer cross-file navigation reads linked files through the host.
	unsigned hostCommands() const override { return HostCommand::ReadFile; }
private:
	const std::wstring& cssSection() const override
	{
		static const std::wstring s = L"RST";
		return s;
	}
	const std::wstring& loaderDirectory() const override
	{
		static const std::wstring s = L"rst";
		return s;
	}
	const std::wstring& filenamePlaceholder() const override
	{
		static const std::wstring s = L"__RST_FILENAME__";
		return s;
	}
};
//------------------------------------------------------------------------