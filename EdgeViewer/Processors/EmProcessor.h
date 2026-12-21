#pragma once

#include "BaseFileProcessor.h"

//------------------------------------------------------------------------
class EmProcessor : public BaseFileProcessor
{
public:
	virtual bool supportsEncodingOverride() const override { return true; }
	// The loader's "Save" buttons write attachments through the host.
	unsigned hostCommands() const override { return HostCommand::SaveAttachment; }

private:
	const std::wstring& cssSection() const override
	{
		static const std::wstring s = L"EML";
		return s;
	}
	const std::wstring& loaderDirectory() const override
	{
		static const std::wstring s = L"eml";
		return s;
	}
	const std::wstring& filenamePlaceholder() const override
	{
		static const std::wstring s = L"__EML_FILENAME__";
		return s;
	}
};
//------------------------------------------------------------------------