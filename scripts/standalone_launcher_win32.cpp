#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <compressapi.h>
#include <shlobj.h>
#include <cstdint>
#include <cstring>

namespace
{
    constexpr uint16_t kPayloadResourceId = 2000;
    constexpr char kMagic[8] = {'E', 'F', 'H', 'U', 'D', 'L', 'Z', '1'};
    constexpr uint64_t kMaxUncompressedBytes = 256ull * 1024ull * 1024ull;
    constexpr uint32_t kMaxBundleFiles = 64u;

#pragma pack(push, 1)
    struct BundleHeader
    {
        char Magic[8];
        char BundleHash[16];
        uint64_t UncompressedSize;
    };

    struct ReadyMarker
    {
        char Magic[8];
        char BundleHash[16];
        uint64_t MainExeSize;
    };
#pragma pack(pop)

    static_assert(sizeof(BundleHeader) == 32, "BundleHeader must be 32 bytes");
    static_assert(sizeof(ReadyMarker) == 32, "ReadyMarker must be 32 bytes");

    bool IsHexAscii(char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    }

    bool IsSafeFlatFileName(const char* utf8, uint32_t len)
    {
        if (!utf8 || len == 0 || len > 180) return false;
        if (utf8[0] == '.' || utf8[0] == '/' || utf8[0] == '\\') return false;
        for (uint32_t i = 0; i < len; i++)
        {
            const unsigned char ch = static_cast<unsigned char>(utf8[i]);
            if (ch < 0x20 || ch == ':' || ch == '/' || ch == '\\' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' ||
                ch == '|')
            {
                return false;
            }
            if (ch == '.' && i + 1u < len && utf8[i + 1u] == '.') return false;
        }
        return true;
    }

    bool QueryExistingFileSize(const wchar_t* path, uint64_t* outSize)
    {
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (!::GetFileAttributesExW(path, GetFileExInfoStandard, &fad)) return false;
        if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
        if (outSize) *outSize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | static_cast<uint64_t>(fad.nFileSizeLow);
        return true;
    }

    bool WriteAllBytes(HANDLE hFile, const uint8_t* data, uint64_t totalBytes)
    {
        uint64_t writtenTotal = 0;
        while (writtenTotal < totalBytes)
        {
            const uint64_t rem = totalBytes - writtenTotal;
            const DWORD chunk = rem > 0x4000000ull ? 0x4000000u : static_cast<DWORD>(rem);
            DWORD wrote = 0;
            if (!::WriteFile(hFile, data + writtenTotal, chunk, &wrote, nullptr) || wrote != chunk) return false;
            writtenTotal += wrote;
        }
        return true;
    }

    bool AtomicWriteBundleFile(const wchar_t* cacheDir, uint32_t idx, const wchar_t* relName, const uint8_t* data, uint64_t dataLen)
    {
        wchar_t finalPath[MAX_PATH * 2] = {};
        wchar_t tmpPath[MAX_PATH * 2] = {};
        if (::wsprintfW(finalPath, L"%s\\%s", cacheDir, relName) <= 0) return false;
        if (::wsprintfW(tmpPath, L"%s\\_%lu_%u.tmp", cacheDir, ::GetCurrentProcessId(), idx) <= 0) return false;

        HANDLE hTmp = ::CreateFileW(tmpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hTmp == INVALID_HANDLE_VALUE) return false;
        const bool okWrite = WriteAllBytes(hTmp, data, dataLen);
        ::CloseHandle(hTmp);
        if (!okWrite)
        {
            ::DeleteFileW(tmpPath);
            return false;
        }

        if (::MoveFileExW(tmpPath, finalPath, MOVEFILE_REPLACE_EXISTING)) return true;

        // If another instance is already running from this exact immutable BundleHash directory,
        // verify the locked file on disk already has the exact expected byte length.
        ::DeleteFileW(tmpPath);
        uint64_t existingLen = 0;
        return QueryExistingFileSize(finalPath, &existingLen) && existingLen == dataLen;
    }

    bool IsCacheReady(const wchar_t* cacheDir, const BundleHeader& hdr)
    {
        wchar_t readyPath[MAX_PATH * 2] = {};
        wchar_t exePath[MAX_PATH * 2] = {};
        if (::wsprintfW(readyPath, L"%s\\.ready", cacheDir) <= 0) return false;
        if (::wsprintfW(exePath, L"%s\\EndfieldTradeHUD.exe", cacheDir) <= 0) return false;

        HANDLE hReady = ::CreateFileW(readyPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hReady == INVALID_HANDLE_VALUE) return false;

        ReadyMarker marker = {};
        DWORD got = 0;
        const bool readOk = (::ReadFile(hReady, &marker, sizeof(marker), &got, nullptr) != FALSE) && (got == sizeof(marker));
        ::CloseHandle(hReady);
        if (!readOk) return false;
        if (std::memcmp(marker.Magic, kMagic, 8) != 0 || std::memcmp(marker.BundleHash, hdr.BundleHash, 16) != 0 ||
            marker.MainExeSize < 1024ull * 1024ull)
        {
            return false;
        }

        uint64_t diskExeSize = 0;
        return QueryExistingFileSize(exePath, &diskExeSize) && diskExeSize == marker.MainExeSize;
    }

    bool ExtractBundleToCache(const wchar_t* cacheDir, const BundleHeader& hdr, const uint8_t* compData, SIZE_T compSize)
    {
        if (compSize == 0 || hdr.UncompressedSize < 16 || hdr.UncompressedSize > kMaxUncompressedBytes) return false;

        auto* rawBuf = static_cast<uint8_t*>(
            ::VirtualAlloc(nullptr, static_cast<SIZE_T>(hdr.UncompressedSize), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!rawBuf) return false;

        COMPRESSOR_HANDLE dec = nullptr;
        SIZE_T decompBytes = 0;
        const bool decOk =
            (::CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &dec) != FALSE) &&
            (::Decompress(dec, compData, compSize, rawBuf, static_cast<SIZE_T>(hdr.UncompressedSize), &decompBytes) != FALSE) &&
            (decompBytes == static_cast<SIZE_T>(hdr.UncompressedSize));
        if (dec) ::CloseDecompressor(dec);
        if (!decOk)
        {
            ::VirtualFree(rawBuf, 0, MEM_RELEASE);
            return false;
        }

        uint64_t cursor = 0;
        uint32_t fileCount = 0;
        std::memcpy(&fileCount, rawBuf, sizeof(uint32_t));
        cursor += sizeof(uint32_t);
        if (fileCount == 0 || fileCount > kMaxBundleFiles)
        {
            ::VirtualFree(rawBuf, 0, MEM_RELEASE);
            return false;
        }

        uint64_t mainExeSize = 0;
        bool extractedAll = true;
        for (uint32_t i = 0; i < fileCount; i++)
        {
            if (cursor + sizeof(uint32_t) > hdr.UncompressedSize)
            {
                extractedAll = false;
                break;
            }
            uint32_t nameLen = 0;
            std::memcpy(&nameLen, rawBuf + cursor, sizeof(uint32_t));
            cursor += sizeof(uint32_t);
            if (cursor + nameLen + sizeof(uint64_t) > hdr.UncompressedSize)
            {
                extractedAll = false;
                break;
            }
            const char* utf8Name = reinterpret_cast<const char*>(rawBuf + cursor);
            if (!IsSafeFlatFileName(utf8Name, nameLen))
            {
                extractedAll = false;
                break;
            }
            cursor += nameLen;

            uint64_t dataLen = 0;
            std::memcpy(&dataLen, rawBuf + cursor, sizeof(uint64_t));
            cursor += sizeof(uint64_t);
            if (dataLen > hdr.UncompressedSize - cursor)
            {
                extractedAll = false;
                break;
            }
            const uint8_t* fileBytes = rawBuf + cursor;
            cursor += dataLen;

            wchar_t wideName[256] = {};
            const int wLen = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8Name, static_cast<int>(nameLen), wideName, 255);
            if (wLen <= 0)
            {
                extractedAll = false;
                break;
            }
            wideName[wLen] = L'\0';

            if (!AtomicWriteBundleFile(cacheDir, i, wideName, fileBytes, dataLen))
            {
                extractedAll = false;
                break;
            }
            if (::lstrcmpiW(wideName, L"EndfieldTradeHUD.exe") == 0) mainExeSize = dataLen;
        }

        ::VirtualFree(rawBuf, 0, MEM_RELEASE);
        if (!extractedAll || cursor != hdr.UncompressedSize || mainExeSize == 0) return false;

        ReadyMarker marker = {};
        std::memcpy(marker.Magic, kMagic, 8);
        std::memcpy(marker.BundleHash, hdr.BundleHash, 16);
        marker.MainExeSize = mainExeSize;
        return AtomicWriteBundleFile(cacheDir, 999u, L".ready", reinterpret_cast<const uint8_t*>(&marker), sizeof(marker));
    }

    const wchar_t* ExtractCommandTail(const wchar_t* fullCmd)
    {
        if (!fullCmd) return L"";
        const wchar_t* p = fullCmd;
        while (*p == L' ' || *p == L'\t')
            ++p;
        if (*p == L'"')
        {
            ++p;
            while (*p && *p != L'"')
                ++p;
            if (*p == L'"') ++p;
        }
        else
        {
            while (*p && *p != L' ' && *p != L'\t')
                ++p;
        }
        while (*p == L' ' || *p == L'\t')
            ++p;
        return p;
    }
} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int)
{
    HRSRC hResInfo = ::FindResourceW(hInstance, MAKEINTRESOURCEW(kPayloadResourceId), RT_RCDATA);
    if (!hResInfo)
    {
        ::MessageBoxW(nullptr, L"Standalone runtime payload resource (2000) is missing.", L"EndfieldTradeHUD", MB_ICONERROR | MB_OK);
        return 1;
    }
    const DWORD resSize = ::SizeofResource(hInstance, hResInfo);
    HGLOBAL hResData = ::LoadResource(hInstance, hResInfo);
    const auto* resBytes = static_cast<const uint8_t*>(hResData ? ::LockResource(hResData) : nullptr);
    if (!resBytes || resSize <= sizeof(BundleHeader))
    {
        ::MessageBoxW(nullptr, L"Standalone runtime payload is corrupted.", L"EndfieldTradeHUD", MB_ICONERROR | MB_OK);
        return 1;
    }

    BundleHeader hdr = {};
    std::memcpy(&hdr, resBytes, sizeof(BundleHeader));
    if (std::memcmp(hdr.Magic, kMagic, 8) != 0)
    {
        ::MessageBoxW(nullptr, L"Invalid standalone bundle magic.", L"EndfieldTradeHUD", MB_ICONERROR | MB_OK);
        return 1;
    }
    wchar_t hashWide[17] = {};
    for (int i = 0; i < 16; i++)
    {
        if (!IsHexAscii(hdr.BundleHash[i])) return 1;
        hashWide[i] = static_cast<wchar_t>(hdr.BundleHash[i]);
    }
    hashWide[16] = L'\0';

    wchar_t baseLocal[MAX_PATH] = {};
    DWORD envLen = ::GetEnvironmentVariableW(L"LOCALAPPDATA", baseLocal, MAX_PATH);
    if (envLen == 0 || envLen >= MAX_PATH)
    {
        if (FAILED(::SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, baseLocal)))
        {
            if (::GetTempPathW(MAX_PATH, baseLocal) == 0) return 1;
        }
    }
    const int baseLen = ::lstrlenW(baseLocal);
    if (baseLen > 0 && (baseLocal[baseLen - 1] == L'\\' || baseLocal[baseLen - 1] == L'/')) baseLocal[baseLen - 1] = L'\0';

    wchar_t appDir[MAX_PATH * 2] = {};
    wchar_t rtDir[MAX_PATH * 2] = {};
    wchar_t cacheDir[MAX_PATH * 2] = {};
    ::wsprintfW(appDir, L"%s\\EndfieldTradeHUD", baseLocal);
    ::wsprintfW(rtDir, L"%s\\runtime", appDir);
    ::wsprintfW(cacheDir, L"%s\\%s", rtDir, hashWide);
    ::CreateDirectoryW(appDir, nullptr);
    ::CreateDirectoryW(rtDir, nullptr);
    ::CreateDirectoryW(cacheDir, nullptr);

    if (!IsCacheReady(cacheDir, hdr))
    {
        const uint8_t* compPtr = resBytes + sizeof(BundleHeader);
        const SIZE_T compLen = static_cast<SIZE_T>(resSize - sizeof(BundleHeader));
        if (!ExtractBundleToCache(cacheDir, hdr, compPtr, compLen))
        {
            ::MessageBoxW(nullptr, L"Failed to unpack EndfieldTradeHUD standalone runtime cache.", L"EndfieldTradeHUD",
                          MB_ICONERROR | MB_OK);
            return 1;
        }
    }

    wchar_t targetExe[MAX_PATH * 2] = {};
    ::wsprintfW(targetExe, L"%s\\EndfieldTradeHUD.exe", cacheDir);

    const wchar_t* tail = ExtractCommandTail(::GetCommandLineW());
    const int cmdChars = ::lstrlenW(targetExe) + ::lstrlenW(tail) + 16;
    auto* cmdBuf = static_cast<wchar_t*>(
        ::VirtualAlloc(nullptr, static_cast<SIZE_T>(cmdChars) * sizeof(wchar_t), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!cmdBuf) return 1;
    if (tail[0] != L'\0')
        ::wsprintfW(cmdBuf, L"\"%s\" %s", targetExe, tail);
    else
        ::wsprintfW(cmdBuf, L"\"%s\"", targetExe);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    const BOOL launched = ::CreateProcessW(targetExe, cmdBuf, nullptr, nullptr, FALSE, 0, nullptr, cacheDir, &si, &pi);
    ::VirtualFree(cmdBuf, 0, MEM_RELEASE);
    if (!launched)
    {
        ::MessageBoxW(nullptr, L"Failed to launch unpacked EndfieldTradeHUD.exe.", L"EndfieldTradeHUD", MB_ICONERROR | MB_OK);
        return 1;
    }

    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return 0;
}
