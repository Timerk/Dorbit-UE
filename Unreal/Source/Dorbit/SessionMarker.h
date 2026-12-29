#pragma once

#include "FlightReports.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#if __has_include("Windows/WindowsHWrapper.h")
#include "Windows/WindowsHWrapper.h"
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace FlightReports
{
// First active client owns the marker until normal shutdown or process exit.
// A second client skips recording. It cannot consume or clear another session.
class SessionMarker
{
public:
    SessionMarker() = default;
    SessionMarker(const SessionMarker&) = delete;
    SessionMarker& operator=(const SessionMarker&) = delete;
    ~SessionMarker() { release(); }

    Notice start(std::wstring base)
    {
        if (marker != INVALID_HANDLE_VALUE || !localFolder(base)) return Notice::None;
        const auto root = base + L"\\DorbitUE";
        const auto folder = root + L"\\Reports";
        if (!directory(root) || !directory(folder)) return Notice::None;
        BY_HANDLE_FILE_INFORMATION previous{};
        marker = exclusive(folder + L"\\Session.active", previous);
        if (marker == INVALID_HANDLE_VALUE) return Notice::None;
        constexpr char active[] = "Dorbit active 1\r\n";
        const bool interrupted = previous.nFileSizeLow != 0;
        if (interrupted && (previous.nFileSizeLow != sizeof(active) - 1 || !signature(marker, active)))
        {
            release(); // Unrecognized data is neither a report nor ours to replace.
            return Notice::None;
        }
        const bool saved = interrupted && report(folder, previous.ftLastWriteTime);
        if (!write(marker, active, sizeof(active) - 1)) release();
        return !interrupted ? Notice::None : saved ? Notice::Saved : Notice::Unsaved;
    }

    // Only the engine's normal pre-exit callback acknowledges a clean session.
    void finish()
    {
        if (marker == INVALID_HANDLE_VALUE) return;
        write(marker, "", 0);
        release();
    }

private:
    HANDLE marker = INVALID_HANDLE_VALUE;

    void release()
    {
        if (marker != INVALID_HANDLE_VALUE) CloseHandle(marker);
        marker = INVALID_HANDLE_VALUE;
    }

    static bool plainFolder(const std::wstring& folder)
    {
        const auto flags = GetFileAttributesW(folder.c_str());
        return flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) &&
            !(flags & FILE_ATTRIBUTE_REPARSE_POINT);
    }

    static bool localFolder(std::wstring& path)
    {
        std::replace(path.begin(), path.end(), L'/', L'\\');
        while (!path.empty() && path.back() == L'\\') path.pop_back();
        if (path.size() < 4 || path[1] != L':' || path[2] != L'\\' ||
            GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED) return false;
        // Never follow a redirected profile or a junction into another location.
        for (auto end = path.find(L'\\', 3); end != std::wstring::npos; end = path.find(L'\\', end + 1))
            if (!plainFolder(path.substr(0, end))) return false;
        return plainFolder(path);
    }

    static bool directory(const std::wstring& path)
    {
        if (!CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
        return plainFolder(path);
    }

    static HANDLE exclusive(const std::wstring& path, BY_HANDLE_FILE_INFORMATION& info)
    {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file != INVALID_HANDLE_VALUE && (!GetFileInformationByHandle(file, &info) ||
            info.nNumberOfLinks != 1 || info.nFileSizeHigh ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))))
        {
            CloseHandle(file);
            return INVALID_HANDLE_VALUE;
        }
        return file;
    }

    template<size_t N>
    static bool signature(HANDLE file, const char (&expected)[N])
    {
        char bytes[N]{};
        DWORD read = 0;
        return ReadFile(file, bytes, N - 1, &read, nullptr) && read == N - 1 &&
            std::memcmp(bytes, expected, N - 1) == 0;
    }

    static bool write(HANDLE file, const char* text, DWORD size)
    {
        DWORD written = 0;
        return SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) && SetEndOfFile(file) &&
            (!size || (WriteFile(file, text, size, &written, nullptr) && written == size)) &&
            FlushFileBuffers(file);
    }

    // Construct a bounded record solely from fixed text and UTC clock fields.
    // Never inspect the command line, settings, save data, logs or crash dumps.
    static bool report(const std::wstring& folder, FILETIME started)
    {
        SYSTEMTIME from{}, now{};
        if (!FileTimeToSystemTime(&started, &from)) return false;
        GetSystemTime(&now);
        constexpr char heading[] = "Dorbit local session report 1\r\n";
        char text[320];
        const int length = std::snprintf(text, sizeof(text),
            "%sThe previous session ended without a normal exit.\r\n"
            "A forced stop or power loss can also cause this.\r\n"
            "Started UTC   %04d-%02d-%02d %02d:%02d:%02d\r\n"
            "Detected UTC  %04d-%02d-%02d %02d:%02d:%02d\r\n",
            heading, from.wYear, from.wMonth, from.wDay, from.wHour, from.wMinute, from.wSecond,
            now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        if (length <= 0 || size_t(length) >= sizeof(text)) return false;
        BY_HANDLE_FILE_INFORMATION info{};
        HANDLE file = exclusive(folder + L"\\LastSession.txt", info);
        if (file == INVALID_HANDLE_VALUE) return false;
        const bool saved = (!info.nFileSizeLow || (info.nFileSizeLow < sizeof(text) && signature(file, heading))) &&
            write(file, text, DWORD(length));
        return CloseHandle(file) && saved;
    }
};
}
