#include "WlxDetect.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>
#include <sstream>
#include <vector>
#include <cstdlib>

//------------------------------------------------------------------------
std::string BuildDetectString(const mINI::INIStructure& ini)
{
	// convert ext1,ext2,ext3 into EXT="ext1"|EXT="ext2"|EXT="ext3"

	// NOTE(mm): all type sections should be listed here!
	static const std::vector<std::string> secs = { "HTML", "Markdown", "AsciiDoc", "URL", "MHTML", "EML", "RST", "Images", "Other" };

	const auto& extIni = ini.get("Extensions");
	std::string exts;
	auto add = [&exts](const std::string& ext)
	{
		exts += (exts.empty() ? "" : "|") + ("EXT=\"" + ext + "\"");
	};
	for (const auto& sec : secs)
	{
		std::istringstream list(extIni.get(sec));
		for (std::string ext; std::getline(list, ext, ',');)
		{
			// Trimmed as ExtensionInList reads it. An empty token (a
			// missing type, "PNG,,ICO") would match directories, whatever
			// Dirs says.
			const auto first = ext.find_first_not_of(" \t");
			if (first == std::string::npos)
				continue;
			const auto last = ext.find_last_not_of(" \t");
			add(ext.substr(first, last - first + 1));
		}
	}

	if (std::atoi(extIni.get("Dirs").c_str()))
		add("");	// directories match the empty extension
	return exts;
}
//------------------------------------------------------------------------
bool ExtensionInList(const std::string& list, std::string ext)
{
	auto upper = [](std::string& s)
	{
		std::transform(s.begin(), s.end(), s.begin(),
			[](unsigned char c) { return static_cast<char>(std::toupper(c)); });
	};
	if (!ext.empty() && ext.front() == '.')
		ext.erase(0, 1);
	upper(ext);
	std::istringstream is(list);
	for (std::string token; std::getline(is, token, ',');)
	{
		const auto first = token.find_first_not_of(" \t");
		if (first == std::string::npos)
			continue;
		const auto last = token.find_last_not_of(" \t");
		token = token.substr(first, last - first + 1);
		upper(token);
		if (token == ext)
			return true;
	}
	return false;
}
//------------------------------------------------------------------------
bool CopyDetectStringBounded(const std::string& str, char* dest, int maxlen)
{
	// Token format is fixed by BuildDetectString: `EXT="..."` tokens joined
	// by '|' with no '|' inside a token (extension lists are comma-separated
	// and never contain '|'). So cutting after the last '|' within the
	// buffer keeps only whole extensions. If that assumption ever changes,
	// this boundary scan must be revisited.
	if (!dest || maxlen <= 0)
		return false;

	const size_t limit = static_cast<size_t>(maxlen) - 1;	// room for the NUL

	if (str.size() <= limit)
	{
		std::memcpy(dest, str.c_str(), str.size());
		dest[str.size()] = '\0';
		return true;
	}

	if (limit == 0)
	{
		dest[0] = '\0';
		return false;
	}

	// Largest '|' boundary strictly before the limit (ending exactly at the
	// boundary would leave no room for the NUL).
	const size_t cut = str.find_last_of('|', limit - 1);
	if (cut == std::string::npos)
	{
		// Even one token doesn't fit; emit an empty (harmless) string.
		dest[0] = '\0';
		return false;
	}

	size_t len = cut + 1;
	if (str[len - 1] == '|')
		--len;	// drop the trailing boundary separator
	std::memcpy(dest, str.c_str(), len);
	dest[len] = '\0';
	return false;
}
//------------------------------------------------------------------------