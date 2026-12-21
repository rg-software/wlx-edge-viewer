#include "pch.h"
#include "Globals.h"
#include "Navigator.h"
#include "Processors/ProcessorInterface.h"
#include "Processors/DirProcessor.h"
#include "Processors/HtmlProcessor.h"
#include "TestHelpers/TempDir.h"
#include <fstream>

TEST_CASE("to_utf8 + to_utf16 round-trip", "[t1][smoke]") {
    REQUIRE(to_utf16(to_utf8(L"hello world")) == L"hello world");
    REQUIRE(to_utf16(to_utf8(L"")) == L"");
    REQUIRE(to_utf16(to_utf8(L"emoji \xD83D\xDE00")) == L"emoji \xD83D\xDE00");
}

TEST_CASE("to_utf8 known conversions", "[t1][smoke]") {
    REQUIRE(to_utf8(L"hello") == "hello");
    REQUIRE(to_utf8(L"").empty());
}

TEST_CASE("to_utf16 known conversions", "[t1][smoke]") {
    REQUIRE(to_utf16("").empty());
    REQUIRE(to_utf16(std::string("hello")) == L"hello");
}

TEST_CASE("to_int parser", "[t1][smoke]") {
    REQUIRE(to_int(std::string("42")) == 42);
    REQUIRE(to_int(std::string("0")) == 0);
    REQUIRE(to_int(std::string("-1")) == -1);
    REQUIRE(to_int(std::string("123456")) == 123456);
    REQUIRE(to_int(std::string("")) == 0);
    REQUIRE(to_int(std::string("abc")) == 0);
    REQUIRE(to_int(std::string(" 42")) == 42);
}

TEST_CASE("ProcessorInterface::replacePlaceholders", "[t1][smoke]") {
    DirProcessor proc;
    using WSP = ProcessorInterface::WStrPair;

    SECTION("single placeholder replacement") {
        REQUIRE(proc.replacePlaceholders(L"hello __NAME__", {{L"__NAME__", L"World"}}) == L"hello World");
    }
    SECTION("multiple placeholders") {
        REQUIRE(proc.replacePlaceholders(L"__A__ and __B__", {WSP{L"__A__", L"first"}, WSP{L"__B__", L"second"}}) == L"first and second");
    }
    SECTION("no placeholder present is unchanged") {
        REQUIRE(proc.replacePlaceholders(L"plain text", {WSP{L"__X__", L"value"}}) == L"plain text");
    }
    SECTION("placeholder appearing multiple times") {
        REQUIRE(proc.replacePlaceholders(L"__X__ __X__ __X__", {WSP{L"__X__", L"v"}}) == L"v v v");
    }
    SECTION("regex-meaningful characters in value are literal") {
        REQUIRE(proc.replacePlaceholders(L"__P__", {WSP{L"__P__", L"$path\\name"}}) == L"$path\\name");
    }
}

TEST_CASE("DirProcessor::stripTwodots", "[t1][smoke]") {
    DirProcessor proc;
    REQUIRE(proc.stripTwodots("C:\\dir\\..\\") == "C:\\dir\\");
    REQUIRE(proc.stripTwodots("C:\\dir\\file.txt") == "C:\\dir\\file.txt");
    REQUIRE(proc.stripTwodots("C:\\dir\\..") == "C:\\dir\\..");
    REQUIRE(proc.stripTwodots(fs::path(L"")).empty());
}

TEST_CASE("DirProcessor::extensionsToMaskRegex", "[t1][smoke]") {
    DirProcessor proc;

    SECTION("single extension matches only that extension") {
        auto re = proc.extensionsToMaskRegex("png");
        REQUIRE(std::regex_match(std::wstring(L"file.png"), re));
        REQUIRE_FALSE(std::regex_match(std::wstring(L"file.txt"), re));
    }
    SECTION("pipe-separated extensions match all variants") {
        auto re = proc.extensionsToMaskRegex("jpg|png");
        REQUIRE(std::regex_match(std::wstring(L"file.jpg"), re));
        REQUIRE(std::regex_match(std::wstring(L"file.png"), re));
    }
    SECTION("case-insensitive matching") {
        auto re = proc.extensionsToMaskRegex("png");
        REQUIRE(std::regex_match(std::wstring(L"file.PNG"), re));
        REQUIRE(std::regex_match(std::wstring(L"file.Png"), re));
    }
}

TEST_CASE("jsEscape free function", "[t1][smoke]") {
    REQUIRE(jsEscape(L"hello world") == L"hello world");
    REQUIRE(jsEscape(L"") == L"");
    REQUIRE(jsEscape(L"C:\\path") == L"C:\\\\path");
    REQUIRE(jsEscape(L"don't") == L"don\\'t");
    REQUIRE(jsEscape(L"it's C:\\") == L"it\\'s C:\\\\");
}
TEST_CASE("SaveAttachmentToFolder never replaces a file and marks the copy", "[t1]") {
    TempDir td;
    std::vector<uint8_t> first{ 'a' }, second{ 'b' };
    {
        std::ofstream(td.path() / L"report.pdf") << "existing";
    }

    const auto saved = SaveAttachmentToFolder(td.path().wstring(), L"report.pdf", first);
    REQUIRE(saved);
    REQUIRE(saved->filename() == L"report (2).pdf");
    const auto again = SaveAttachmentToFolder(td.path().wstring(), L"report.pdf", second);
    REQUIRE(again);
    REQUIRE(again->filename() == L"report (3).pdf");

    std::ifstream keep(td.path() / L"report.pdf");
    std::string text;
    std::getline(keep, text);
    REQUIRE(text == "existing");

#ifdef _WIN32
    std::filesystem::path stream = *saved;
    stream += L":Zone.Identifier";
    std::ifstream zone(stream, std::ios::binary);
    if (zone) // absent only where the temp folder has no alternate streams
    {
        std::string content((std::istreambuf_iterator<char>(zone)), std::istreambuf_iterator<char>());
        REQUIRE(content == ZoneIdentifierInternet());
    }
#endif
}

TEST_CASE("SanitizeAttachmentName never names a device or a stream", "[t1]") {
    REQUIRE(SanitizeAttachmentName(L"CON.txt") == L"_CON.txt");
    REQUIRE(SanitizeAttachmentName(L"nul") == L"_nul");
    REQUIRE(SanitizeAttachmentName(L"a\x01" L"b.txt") == L"a_b.txt");
    REQUIRE(SanitizeAttachmentName(L"report.pdf:Zone.Identifier") == L"report.pdf_Zone.Identifier");
    REQUIRE(SanitizeAttachmentName(L" .. ") == L"attachment");
    REQUIRE(SanitizeAttachmentName(L"icon.ico") == L"icon.ico");
}

TEST_CASE("ZoneIdentifierInternet names the internet zone", "[t1]") {
    REQUIRE(ZoneIdentifierInternet() == "[ZoneTransfer]\r\nZoneId=3\r\n");
}

TEST_CASE("ExtendedLengthForm prefixes long paths only", "[t1]") {
    const std::wstring dir = L"C:\\" + std::wstring(260, L'a') + L"\\b.md";
    const std::wstring unc = L"\\\\nas\\share\\" + std::wstring(260, L'a');

    REQUIRE(ExtendedLengthForm(L"C:\\short\\b.md", 248) == L"C:\\short\\b.md");
    REQUIRE(ExtendedLengthForm(dir, 248) == L"\\\\?\\" + dir);
    REQUIRE(ExtendedLengthForm(unc, 248) == L"\\\\?\\UNC\\nas\\share\\" + std::wstring(260, L'a'));
    // already extended or a device path: unchanged
    REQUIRE(ExtendedLengthForm(L"\\\\?\\" + dir, 248) == L"\\\\?\\" + dir);
    REQUIRE(ExtendedLengthForm(L"\\\\.\\pipe\\" + std::wstring(260, L'p'), 248) == L"\\\\.\\pipe\\" + std::wstring(260, L'p'));
    // relative: unchanged (ForFileApi makes it absolute first)
    REQUIRE(ExtendedLengthForm(std::wstring(300, L'r'), 248) == std::wstring(300, L'r'));
}
