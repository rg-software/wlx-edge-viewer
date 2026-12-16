#pragma once

#include <mini/ini.h>
#include <string>

// Build the Total Commander detect string from the [Extensions] section.
// Pure: no global state, no COM, no I/O — takes the ini structure as input.
std::string BuildDetectString(const mINI::INIStructure& ini);

// Whether `ext` (with or without its dot, any case) is one of the
// comma-separated extensions in `list`, compared as BuildDetectString
// reads them: each trimmed of spaces and tabs, case ignored. The plugin
// must accept every file its detect string lets Total Commander send.
bool ExtensionInList(const std::string& list, std::string ext);

// Fill `dest` (buffer of `maxlen` chars, NUL-terminated) with as many whole
// extension tokens from `str` as fit, stopping at a token boundary so no
// extension is partially written. Returns true if the entire string was
// copied; false if some tokens were omitted (dest then holds the maximal
// whole-token prefix).
// Pure: no global state, no COM, no I/O.
bool CopyDetectStringBounded(const std::string& str, char* dest, int maxlen);