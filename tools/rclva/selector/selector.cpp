/*

*************************************************************************

Retrocycles RCL -- client selector for the RCLVA kit
Copyright (C) 2026 Retrocycles League

**************************************************************************

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

***************************************************************************

One program at the root of the kit. It shows the kit's game clients as
cards, starts the one the player picks, and exits.

    kit\Retrocycles-RCL.exe       this program
    kit\clients\<name>\           a client package (bin\armagetronad.exe, config\, ...)
    kit\profiles\<name>\          that client's own profile, made on first start
    kit\profiles\select.cfg       the last choice made in the window
    kit\fonts\SpaceGrotesk.ttf    the interface font (Segoe UI without it)
    kit\rclva-connect.exe         the RCLVA connector
    kit\rclva-connect.cfg         where it connects; written by the lab (lab\start-lab.cmd)
    kit\profiles\rclva\           this device's RCLVA key and certificate, shared by
                                 both clients, and connect.log

A client is started the way its own packaged launcher starts it
(src/win32/rclLauncher.cpp in armagetronad-rcl): the package as data
directory, its config folder, and a profile. The profile here is the kit's,
never the player's own in %APPDATA%. The folders are given in full, except
in a kit whose own path has letters beyond ASCII: the game cannot read
those, so there they are given from the client's working directory.

With rclva-connect.cfg in the kit, the client is started through the
connector instead: rclva-connect.exe gets the client's program and the same
arguments, starts it, reports that program's SHA-256 as the build, and
tunnels it to the verified server; the game is told to join the connector's
local address ({address}) unless --connect was passed on. So the two clients
are one device with two build fingerprints. The connector runs without a
window; what it says goes to profiles\rclva\connect.log. Without the file
the client is started directly, and the install check always is.

Command line:
    --client <name>         start that client without showing the window
    --rcl-check-install     no window, no message boxes: run the install check
                            of the client named with --client, or of every
                            client, wait for it and return its result
    --render <file.png>     draw what the window would show into a PNG and
                            exit (tests). With --client that card is the
                            selected one; --render-dpi <n> sets the scale.
    anything else           is passed on to the game

Environment, for tests: with RCL_WINDOW_BACKGROUND=1 the window opens
without taking the keyboard, at SDL_VIDEO_WINDOW_POS=<x>,<y> when that is
set, and errors go to standard error only, never into a message box. These
are the variables that keep a test game client off the desktop, so one
environment covers both programs.

Nothing here knows a build number. Names come from the list below, versions
from the packages.

*/

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <objbase.h>
#include <d2d1.h>
#include <dwrite_3.h>
#include <wincodec.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

namespace
{
// The kit's clients, left to right. When nothing is remembered, the last
// one that is there is the selected one.
wchar_t const *const kClientNames[] = { L"classic", L"new" };
int const kClientCount = sizeof(kClientNames) / sizeof(kClientNames[0]);

wchar_t const kTitle[] = L"Retrocycles RCL";
wchar_t const kWindowClass[] = L"RclClientSelect";
wchar_t const kWordmarkLead[] = L"retrocycles ";
wchar_t const kWordmark[] = L"rcl";

// The RCL client's palette (src/ui/uRclTheme.cpp).
unsigned const kCanvas = 0x141617;
unsigned const kCard = 0x2A2C2E;
unsigned const kAccent = 0xEEFF41;
unsigned const kText = 0xFAFAFA;
unsigned const kTextSecondary = 0xB2B4B5;

// Layout in logical pixels: one real pixel at 96 dpi.
float const kWidth = 560;
float const kHeight = 320;
float const kMargin = 28;
float const kGap = 16;
float const kCardTop = 92;
float const kCardBottom = 292;
float const kCardRadius = 8;
float const kCardPad = 22;
float const kOutline = 3;
float const kTitleBaseline = 56;
float const kTitleSize = 24;
float const kNameSize = 34;
float const kVersionSize = 12.5f;
float const kVersionPitch = 17;
float const kCloseSize = 28;

int const kHitNone = -1;
int const kHitClose = -2;

bool g_quiet = false;   // no message boxes: --rcl-check-install, --render, tests

// A test runs this program: its window must not take the keyboard, and
// nothing may open on top of what the player is doing.
bool InBackground()
{
    wchar_t value[8] = {};
    DWORD const length = GetEnvironmentVariableW(L"RCL_WINDOW_BACKGROUND", value, 8);
    return length == 1 && value[0] == L'1';
}

// ---------------------------------------------------------------- text

std::wstring FromUtf8(std::string const &bytes)
{
    char const *data = bytes.data();
    int size = static_cast<int>(bytes.size());
    if (size >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
            static_cast<unsigned char>(data[1]) == 0xBB &&
            static_cast<unsigned char>(data[2]) == 0xBF)
    {
        data += 3;
        size -= 3;
    }
    if (size <= 0)
        return std::wstring();
    int const length = MultiByteToWideChar(CP_UTF8, 0, data, size, 0, 0);
    if (length <= 0)
        return std::wstring();
    std::wstring text(length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, data, size, &text[0], length);
    return text;
}

std::string ToUtf8(std::wstring const &text)
{
    if (text.empty())
        return std::string();
    int const size = static_cast<int>(text.size());
    int const length = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, 0, 0, 0, 0);
    if (length <= 0)
        return std::string();
    std::string bytes(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), size, &bytes[0], length, 0, 0);
    return bytes;
}

bool IsSpace(wchar_t character)
{
    return character == L' ' || character == L'\t' || character == L'\r' ||
           character == L'\n';
}

std::wstring Trim(std::wstring const &text)
{
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && IsSpace(text[begin]))
        ++begin;
    while (end > begin && IsSpace(text[end - 1]))
        --end;
    return text.substr(begin, end - begin);
}

std::wstring Lower(std::wstring text)
{
    for (wchar_t &character: text)
        if (character >= L'A' && character <= L'Z')
            character = static_cast<wchar_t>(character - L'A' + L'a');
    return text;
}

std::vector<std::wstring> Lines(std::wstring const &text)
{
    std::vector<std::wstring> lines;
    size_t begin = 0;
    while (begin <= text.size())
    {
        size_t end = text.find(L'\n', begin);
        if (end == std::wstring::npos)
            end = text.size();
        lines.push_back(Trim(text.substr(begin, end - begin)));
        begin = end + 1;
    }
    return lines;
}

// ---------------------------------------------------------------- errors

std::wstring WindowsError(DWORD error)
{
    wchar_t *message = 0;
    DWORD const length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        0, error, 0, reinterpret_cast<wchar_t *>(&message), 0, 0);

    std::wstring result;
    if (length && message)
        result = Trim(std::wstring(message, length));
    else
        result = L"Windows error " + std::to_wstring(error);
    if (message)
        LocalFree(message);

    // Some messages have a place for a file name ("%1 is not a valid Win32
    // application"). The file is named above the message.
    size_t const place = result.find(L"%1");
    if (place != std::wstring::npos)
        result.replace(place, 2, place ? L"this program" : L"This program");
    return result;
}

// Says what went wrong: in a message box, and on standard error when a
// script has given this program one.
int Fail(HWND owner, std::wstring const &what, DWORD error, bool withReason)
{
    std::wstring message(what);
    if (withReason)
        message += L"\n\n" + WindowsError(error);

    HANDLE const output = GetStdHandle(STD_ERROR_HANDLE);
    if (output && output != INVALID_HANDLE_VALUE)
    {
        std::string const bytes = ToUtf8(message + L"\r\n");
        DWORD written = 0;
        WriteFile(output, bytes.data(), static_cast<DWORD>(bytes.size()), &written, 0);
    }

    if (!g_quiet)
        MessageBoxW(owner, message.c_str(), kTitle, MB_OK | MB_ICONERROR);
    return static_cast<int>(error ? error : ERROR_GEN_FAILURE);
}

// ---------------------------------------------------------------- files

bool ModulePath(std::wstring &path, DWORD &error)
{
    DWORD size = 256;
    while (true)
    {
        std::vector<wchar_t> buffer(size);
        SetLastError(ERROR_SUCCESS);
        DWORD const length = GetModuleFileNameW(0, &buffer[0], size);
        if (!length)
        {
            error = GetLastError();
            return false;
        }
        if (length < size)
        {
            path.assign(&buffer[0], length);
            return true;
        }
        if (size == 32768)
            break;
        size = size > 16384 ? 32768 : size * 2;
    }

    error = ERROR_INSUFFICIENT_BUFFER;
    return false;
}

// Quotes one argument so that CommandLineToArgvW and the C runtime read it
// back unchanged, as the packaged launcher does.
std::wstring QuoteArgument(std::wstring const &argument)
{
    std::wstring quoted(1, L'"');
    size_t backslashes = 0;
    for (wchar_t character: argument)
    {
        if (character == L'\\')
        {
            ++backslashes;
        }
        else if (character == L'"')
        {
            quoted.append(backslashes * 2 + 1, L'\\');
            quoted += character;
            backslashes = 0;
        }
        else
        {
            quoted.append(backslashes, L'\\');
            backslashes = 0;
            quoted += character;
        }
    }
    quoted.append(backslashes * 2, L'\\');
    quoted += L'"';
    return quoted;
}

bool IsDirectory(std::wstring const &path)
{
    DWORD const attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool IsFile(std::wstring const &path)
{
    DWORD const attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool MakeDirectory(std::wstring const &path)
{
    if (IsDirectory(path))
        return true;
    if (CreateDirectoryW(path.c_str(), 0))
        return true;
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        if (IsDirectory(path))
            return true;
        SetLastError(ERROR_DIRECTORY);
    }
    return false;
}

// The start of a small text file, read as UTF-8.
std::wstring ReadText(std::wstring const &path)
{
    HANDLE const file = CreateFileW(
        path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE)
        return std::wstring();

    std::string bytes;
    char buffer[4096];
    DWORD count = 0;
    while (bytes.size() < 65536 &&
            ReadFile(file, buffer, sizeof(buffer), &count, 0) && count)
        bytes.append(buffer, count);
    CloseHandle(file);
    return FromUtf8(bytes);
}

bool WriteText(std::wstring const &path, std::wstring const &text)
{
    HANDLE const file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, 0,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    std::string const bytes = ToUtf8(text);
    DWORD written = 0;
    bool const good =
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, 0) &&
        written == bytes.size();
    CloseHandle(file);
    return good;
}

// A function of a Windows system library, loaded from the system folder
// only: a library of the same name lying next to this program is never
// used. 0 when this Windows does not have it.
template <class Function>
Function SystemFunction(wchar_t const *library, char const *name)
{
    wchar_t folder[MAX_PATH] = {};
    UINT const length = GetSystemDirectoryW(folder, MAX_PATH);
    if (!length || length >= MAX_PATH)
        return 0;
    std::wstring const path = std::wstring(folder, length) + L"\\" + library;
    HMODULE const module =
        LoadLibraryExW(path.c_str(), 0, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module)
        return 0;
    return reinterpret_cast<Function>(
        reinterpret_cast<void (*)(void)>(GetProcAddress(module, name)));
}

// ---------------------------------------------------------------- versions

// One short printable line. Of a line of Markdown, what stands in code
// quotes.
std::wstring CleanVersion(std::wstring const &raw)
{
    std::wstring text = Trim(raw);
    size_t const open = text.find(L'`');
    size_t const close = open == std::wstring::npos ? open : text.find(L'`', open + 1);
    if (close != std::wstring::npos)
        text = text.substr(open + 1, close - open - 1);

    std::wstring version;
    for (wchar_t character: text)
    {
        if (character == L'`' || character == L'*')
            continue;
        if (character < 32)
            break;
        version += character;
    }
    version = Trim(version);
    if (version.size() > 64)
        version.resize(64);
    return version;
}

std::wstring FirstLine(std::wstring const &path)
{
    for (std::wstring const &line: Lines(ReadText(path)))
        if (!line.empty())
            return CleanVersion(line);
    return std::wstring();
}

// What follows label on the first line that has it.
std::wstring AfterLabel(std::wstring const &path, wchar_t const *label)
{
    for (std::wstring const &line: Lines(ReadText(path)))
    {
        size_t const at = Lower(line).find(label);
        if (at != std::wstring::npos)
        {
            std::wstring const version = CleanVersion(line.substr(at + wcslen(label)));
            if (!version.empty())
                return version;
        }
    }
    return std::wstring();
}

// The product version in a program's version resource.
std::wstring ResourceVersion(std::wstring const &path)
{
    typedef DWORD (WINAPI *SizeFunction)(LPCWSTR, LPDWORD);
    typedef BOOL (WINAPI *InfoFunction)(LPCWSTR, DWORD, DWORD, LPVOID);
    typedef BOOL (WINAPI *QueryFunction)(LPCVOID, LPCWSTR, LPVOID *, PUINT);
    static SizeFunction const getSize =
        SystemFunction<SizeFunction>(L"version.dll", "GetFileVersionInfoSizeW");
    static InfoFunction const getInfo =
        SystemFunction<InfoFunction>(L"version.dll", "GetFileVersionInfoW");
    static QueryFunction const query =
        SystemFunction<QueryFunction>(L"version.dll", "VerQueryValueW");
    if (!getSize || !getInfo || !query || !IsFile(path))
        return std::wstring();

    DWORD ignored = 0;
    DWORD const size = getSize(path.c_str(), &ignored);
    if (!size)
        return std::wstring();
    std::vector<char> info(size);
    if (!getInfo(path.c_str(), 0, size, &info[0]))
        return std::wstring();

    struct Translation { WORD language, codePage; };
    Translation *translation = 0;
    UINT length = 0;
    if (!query(&info[0], L"\\VarFileInfo\\Translation",
               reinterpret_cast<LPVOID *>(&translation), &length) ||
            length < sizeof(Translation) || !translation)
        return std::wstring();

    wchar_t key[64];
    wsprintfW(key, L"\\StringFileInfo\\%04x%04x\\ProductVersion",
              translation->language, translation->codePage);
    wchar_t *value = 0;
    if (!query(&info[0], key, reinterpret_cast<LPVOID *>(&value), &length) ||
            !value || !length)
        return std::wstring();
    return CleanVersion(std::wstring(value, wcsnlen(value, length)));
}

// A package says which build it is in several places. The first that
// answers wins; a package that says nothing shows no version.
std::wstring ReadVersion(std::wstring const &root)
{
    if (!IsDirectory(root))
        return std::wstring();

    std::wstring version = FirstLine(root + L"\\VERSION");
    if (version.empty())
        version = FirstLine(root + L"\\version.txt");
    if (version.empty())    // written by the packaging script
        version = AfterLabel(root + L"\\README.txt", L"build id:");
    if (version.empty())    // the package's own launcher carries it
        version = ResourceVersion(root + L"\\Retrocycles-RCL.exe");
    if (version.empty())
        version = ResourceVersion(root + L"\\bin\\armagetronad.exe");
    if (version.empty())    // the release line only
        version = AfterLabel(root + L"\\README-RCL.md", L"release line:");
    return version;
}

// ---------------------------------------------------------------- the kit

struct Client
{
    std::wstring name;
    std::wstring root;      // kit\clients\<name>
    std::wstring program;   // ...\bin\armagetronad.exe
    std::wstring config;    // ...\config
    std::wstring profile;   // kit\profiles\<name>
    std::wstring version;
    bool ready;
};

struct Kit
{
    std::wstring root;
    std::wstring profiles;  // kit\profiles
    std::wstring connector; // kit\rclva-connect.exe
    std::wstring connectorConfig;   // kit\rclva-connect.cfg: there means "use the connector"
    std::wstring device;    // kit\profiles\rclva
    std::vector<Client> clients;
};

void Probe(Client &client)
{
    client.ready = IsFile(client.program) && IsDirectory(client.config);
    client.version = ReadVersion(client.root);
}

Kit OpenKit(std::wstring const &root)
{
    Kit kit;
    kit.root = root;
    std::wstring const base =
        !root.empty() && root[root.size() - 1] == L'\\' ? root : root + L"\\";
    kit.profiles = base + L"profiles";
    kit.connector = base + L"rclva-connect.exe";
    kit.connectorConfig = base + L"rclva-connect.cfg";
    kit.device = kit.profiles + L"\\rclva";
    for (int i = 0; i < kClientCount; ++i)
    {
        Client client;
        client.name = kClientNames[i];
        client.root = base + L"clients\\" + client.name;
        client.program = client.root + L"\\bin\\armagetronad.exe";
        client.config = client.root + L"\\config";
        client.profile = kit.profiles + L"\\" + client.name;
        client.ready = false;
        Probe(client);
        kit.clients.push_back(client);
    }
    return kit;
}

int FindClient(Kit const &kit, std::wstring const &name)
{
    std::wstring const wanted = Lower(name);
    for (size_t i = 0; i < kit.clients.size(); ++i)
        if (kit.clients[i].name == wanted)
            return static_cast<int>(i);
    return -1;
}

std::wstring ClientNames(Kit const &kit)
{
    std::wstring names;
    for (size_t i = 0; i < kit.clients.size(); ++i)
    {
        if (i)
            names += i + 1 == kit.clients.size() ? L" and " : L", ";
        names += kit.clients[i].name;
    }
    return names;
}

// select.cfg holds one line, "CLIENT <name>".
int ReadChoice(Kit const &kit)
{
    for (std::wstring const &line: Lines(ReadText(kit.profiles + L"\\select.cfg")))
    {
        std::wstring const lower = Lower(line);
        if (lower.size() > 6 && lower.compare(0, 6, L"client") == 0 && IsSpace(lower[6]))
            return FindClient(kit, Trim(lower.substr(6)));
    }
    return -1;
}

void WriteChoice(Kit const &kit, Client const &client)
{
    if (MakeDirectory(kit.profiles))
        WriteText(kit.profiles + L"\\select.cfg", L"CLIENT " + client.name + L"\n");
}

// The card selected when the window opens: the remembered one, else the
// last client that is there.
int FirstSelection(Kit const &kit)
{
    int const remembered = ReadChoice(kit);
    if (remembered >= 0 && kit.clients[remembered].ready)
        return remembered;
    for (int i = static_cast<int>(kit.clients.size()) - 1; i >= 0; --i)
        if (kit.clients[i].ready)
            return i;
    return -1;
}

// What a file holds from a byte offset on, as text (the end of a log).
std::wstring ReadFrom(std::wstring const &path, LONGLONG offset)
{
    HANDLE const file = CreateFileW(
        path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE)
        return std::wstring();

    LARGE_INTEGER to;
    to.QuadPart = offset;
    std::string bytes;
    if (SetFilePointerEx(file, to, 0, FILE_BEGIN))
    {
        char buffer[4096];
        DWORD count = 0;
        while (bytes.size() < 65536 &&
                ReadFile(file, buffer, sizeof(buffer), &count, 0) && count)
            bytes.append(buffer, count);
    }
    CloseHandle(file);
    return FromUtf8(bytes);
}

LONGLONG FileSize(std::wstring const &path)
{
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
        return 0;
    return (static_cast<LONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

// Starts a program without a window, its output appended to a log file. It
// inherits those two handles and nothing else of this program: a script that
// waits for this program's own output is not kept waiting by the child.
bool StartWithLog(std::wstring const &program, std::wstring const &commandLine,
                  std::wstring const &directory, std::wstring const &logPath,
                  PROCESS_INFORMATION &process, DWORD &error)
{
    SECURITY_ATTRIBUTES inherit = {};
    inherit.nLength = sizeof(inherit);
    inherit.bInheritHandle = TRUE;
    HANDLE const log = CreateFileW(
        logPath.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (log == INVALID_HANDLE_VALUE)
    {
        error = GetLastError();
        return false;
    }
    HANDLE const nothing = CreateFileW(
        L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
        OPEN_EXISTING, 0, 0);
    if (nothing == INVALID_HANDLE_VALUE)
    {
        error = GetLastError();
        CloseHandle(log);
        return false;
    }

    HANDLE handles[2] = { log, nothing };
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(0, 1, 0, &size);
    std::vector<char> room(size ? size : 1);
    LPPROC_THREAD_ATTRIBUTE_LIST const list =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(&room[0]);
    bool const listed = size && InitializeProcThreadAttributeList(list, 1, 0, &size);
    bool good = listed &&
                UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          handles, sizeof(handles), 0, 0);
    if (good)
    {
        STARTUPINFOEXW startup = {};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = nothing;
        startup.StartupInfo.hStdOutput = log;
        startup.StartupInfo.hStdError = log;
        startup.lpAttributeList = list;

        std::vector<wchar_t> mutableCommandLine(commandLine.begin(), commandLine.end());
        mutableCommandLine.push_back(L'\0');
        good = CreateProcessW(program.c_str(), &mutableCommandLine[0], 0, 0, TRUE,
                              CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, 0,
                              directory.c_str(), &startup.StartupInfo, &process) != 0;
    }
    if (!good)
        error = GetLastError();
    if (listed)
        DeleteProcThreadAttributeList(list);
    CloseHandle(nothing);
    CloseHandle(log);
    return good;
}

// Starts a client through the connector. Returns 0 when both run, else a
// Windows error code after saying what is wrong.
int StartThroughConnector(Kit const &kit, Client const &client, bool plain,
                          std::vector<std::wstring> const &arguments, HWND owner)
{
    if (!IsFile(kit.connector))
        return Fail(owner, L"This kit is set up for a verified server, but its "
                        L"connector is missing.\n\n" + kit.connector,
                    ERROR_FILE_NOT_FOUND, false);
    if (!MakeDirectory(kit.device))
        return Fail(owner, L"Could not create the folder for this device's key.\n\n" +
                        kit.device, GetLastError(), true);

    // The connector reads its arguments as Unicode and starts the game in the
    // game's own bin folder. For a kit whose path the game cannot read, the
    // game's folders are named from there, and its program from the client's
    // folder, which is the connector's working directory.
    std::wstring const program = plain ? client.program : L"bin\\armagetronad.exe";
    std::wstring const data = plain ? client.root : L"..";
    std::wstring const config = plain ? client.config : L"..\\config";
    std::wstring const profile =
        plain ? client.profile : L"..\\..\\..\\profiles\\" + client.name;

    std::vector<std::wstring> game;
    game.push_back(L"--datadir");
    game.push_back(data);
    game.push_back(L"--configdir");
    game.push_back(config);
    game.push_back(L"--userdatadir");
    game.push_back(profile);
    game.push_back(L"--userconfigdir");
    game.push_back(profile + L"\\config");
    // The game joins the connector's local address, which leads to the
    // verified server, unless the caller says where it should go.
    if (std::find(arguments.begin(), arguments.end(), L"--connect") == arguments.end())
    {
        game.push_back(L"--connect");
        game.push_back(L"{address}");
    }
    game.insert(game.end(), arguments.begin(), arguments.end());

    std::wstring commandLine = QuoteArgument(kit.connector);
    commandLine += L" --dir " + QuoteArgument(kit.device);
    commandLine += L" --client " + QuoteArgument(program);
    commandLine += L" --build-of " + QuoteArgument(program);
    for (std::wstring const &argument: game)
        commandLine += L" --client-arg " + QuoteArgument(argument);

    std::wstring const logPath = kit.device + L"\\connect.log";
    LONGLONG const logStart = FileSize(logPath);
    PROCESS_INFORMATION process = {};
    DWORD error = ERROR_SUCCESS;
    if (!StartWithLog(kit.connector, commandLine, client.root, logPath, process, error))
        return Fail(owner, L"Could not start the connector.\n\n" + kit.connector,
                    error, true);
    CloseHandle(process.hThread);

    // A connector that cannot work says why and ends at once.
    DWORD result = 0;
    bool const ended = WaitForSingleObject(process.hProcess, 700) == WAIT_OBJECT_0 &&
                       GetExitCodeProcess(process.hProcess, &result);
    CloseHandle(process.hProcess);
    if (ended && result)
    {
        std::wstring said;
        for (std::wstring const &line: Lines(ReadFrom(logPath, logStart)))
            if (!Trim(line).empty())
                said = Trim(line);
        std::wstring why = L"The connector stopped at once";
        if (said.compare(0, 5, L"error") == 0 && Trim(said.substr(5)) == L"listen")
            why += L": its local port is in use. Is a client from this kit still running?";
        else if (!said.empty())
            why += L": " + said;
        else
            why += L".";
        return Fail(owner, why + L"\n\n" + logPath, ERROR_GEN_FAILURE, false);
    }
    return 0;
}

// Starts a client. Returns 0 when it runs (or, with wait, its own result),
// else a Windows error code after saying what is wrong.
int StartClient(Kit const &kit, Client const &client,
                std::vector<std::wstring> const &arguments, bool wait, HWND owner)
{
    std::wstring const the = L"The " + client.name + L" client ";
    if (!IsDirectory(client.root))
        return Fail(owner, the + L"is missing.\n\n" + client.root,
                    ERROR_PATH_NOT_FOUND, false);
    if (!IsFile(client.program))
        return Fail(owner, the + L"is incomplete. Its program is missing.\n\n" +
                        client.program, ERROR_FILE_NOT_FOUND, false);
    if (!IsDirectory(client.config))
        return Fail(owner, the + L"is incomplete. Its config folder is missing.\n\n" +
                        client.config, ERROR_PATH_NOT_FOUND, false);

    if (!MakeDirectory(kit.profiles) || !MakeDirectory(client.profile))
        return Fail(owner, L"Could not create the " + client.name +
                        L" profile folder.\n\n" + client.profile,
                    GetLastError(), true);

    // The game reads its command line as 8-bit text. Folder names with
    // letters beyond ASCII reach it garbled and it finds none of its files
    // (seen with the 2026-10 packages). The working directory is set by
    // Windows from the full name, so for such a kit the folders are named
    // from there instead: the same places, spelled in ASCII.
    bool plain = true;
    for (wchar_t character: client.root + client.profile)
        plain = plain && character < 127;

    // A kit set up for a verified server: through the connector. (The install
    // check asks the client about its own files and goes straight to it.)
    if (!wait && IsFile(kit.connectorConfig))
        return StartThroughConnector(kit, client, plain, arguments, owner);

    std::wstring const program = plain ? client.program : L"bin\\armagetronad.exe";
    std::wstring const data = plain ? client.root : L".";
    std::wstring const config = plain ? client.config : L"config";
    std::wstring const profile =
        plain ? client.profile : L"..\\..\\profiles\\" + client.name;

    std::wstring commandLine = QuoteArgument(program);
    commandLine += L" --datadir " + QuoteArgument(data);
    commandLine += L" --configdir " + QuoteArgument(config);
    commandLine += L" --userdatadir " + QuoteArgument(profile);
    commandLine += L" --userconfigdir " + QuoteArgument(profile + L"\\config");
    for (std::wstring const &argument: arguments)
        commandLine += L" " + QuoteArgument(argument);

    std::vector<wchar_t> mutableCommandLine(commandLine.begin(), commandLine.end());
    mutableCommandLine.push_back(L'\0');

    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(client.program.c_str(), &mutableCommandLine[0], 0, 0, FALSE,
                        0, 0, client.root.c_str(), &startup, &process))
        return Fail(owner, L"Could not start the " + client.name + L" client.\n\n" +
                        client.program, GetLastError(), true);

    CloseHandle(process.hThread);
    DWORD result = 0;
    if (wait)
    {
        result = ERROR_GEN_FAILURE;
        if (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
                !GetExitCodeProcess(process.hProcess, &result))
        {
            DWORD const error = GetLastError();
            CloseHandle(process.hProcess);
            return Fail(owner, L"Could not read the " + client.name +
                            L" client's result.", error, true);
        }
    }
    CloseHandle(process.hProcess);
    return static_cast<int>(result);
}

// ---------------------------------------------------------------- drawing

template <class T> class Com
{
public:
    Com() : pointer_(0) {}
    ~Com() { Reset(); }
    T *operator->() const { return pointer_; }
    T *Get() const { return pointer_; }
    T **Put() { Reset(); return &pointer_; }
    void Reset()
    {
        if (pointer_)
        {
            pointer_->Release();
            pointer_ = 0;
        }
    }
    void Attach(T *pointer) { Reset(); pointer_ = pointer; }
    T *Detach() { T *pointer = pointer_; pointer_ = 0; return pointer; }
    explicit operator bool() const { return pointer_ != 0; }

private:
    Com(Com const &);
    Com &operator=(Com const &);
    T *pointer_;
};

struct Graphics
{
    Com<ID2D1Factory> shapes;
    Com<IDWriteFactory> type;
    Com<IDWriteFontCollection> fonts;   // the kit's font; none: system fonts
    Com<IWICImagingFactory> images;
    std::wstring family;

    bool Start(std::wstring const &fontFile);
};

// The kit's font file as a private collection (it is never installed).
// It is a variable font; its named weights become the family's faces.
bool LoadFont(IDWriteFactory5 *factory, std::wstring const &fontFile,
              Com<IDWriteFontCollection> &fonts, std::wstring &family)
{
    Com<IDWriteFontFile> file;
    Com<IDWriteFontSetBuilder1> builder;
    Com<IDWriteFontSet> set;
    Com<IDWriteFontCollection1> collection;
    if (FAILED(factory->CreateFontFileReference(fontFile.c_str(), 0, file.Put())) ||
            FAILED(factory->CreateFontSetBuilder(builder.Put())) ||
            FAILED(builder->AddFontFile(file.Get())) ||
            FAILED(builder->CreateFontSet(set.Put())) ||
            FAILED(factory->CreateFontCollectionFromFontSet(set.Get(), collection.Put())) ||
            !collection->GetFontFamilyCount())
        return false;

    UINT32 index = 0;
    BOOL exists = FALSE;
    family = L"Space Grotesk";
    if (FAILED(collection->FindFamilyName(family.c_str(), &index, &exists)) || !exists)
    {
        // another font under the file's name: use what it holds
        Com<IDWriteFontFamily1> first;
        Com<IDWriteLocalizedStrings> names;
        UINT32 length = 0;
        if (FAILED(collection->GetFontFamily(0, first.Put())) ||
                FAILED(first->GetFamilyNames(names.Put())) ||
                !names->GetCount() || FAILED(names->GetStringLength(0, &length)))
            return false;
        std::vector<wchar_t> name(length + 1);
        if (FAILED(names->GetString(0, &name[0], length + 1)))
            return false;
        family.assign(&name[0], length);
    }
    fonts.Attach(collection.Detach());
    return true;
}

bool Graphics::Start(std::wstring const &fontFile)
{
    typedef HRESULT (WINAPI *ShapesFunction)(D2D1_FACTORY_TYPE, REFIID,
                                             D2D1_FACTORY_OPTIONS const *, void **);
    typedef HRESULT (WINAPI *TypeFunction)(DWRITE_FACTORY_TYPE, REFIID, IUnknown **);
    ShapesFunction const createShapes =
        SystemFunction<ShapesFunction>(L"d2d1.dll", "D2D1CreateFactory");
    TypeFunction const createType =
        SystemFunction<TypeFunction>(L"dwrite.dll", "DWriteCreateFactory");
    if (!createShapes || !createType)
        return false;

    if (FAILED(createShapes(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), 0,
                            reinterpret_cast<void **>(shapes.Put()))))
        return false;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER,
                                __uuidof(IWICImagingFactory),
                                reinterpret_cast<void **>(images.Put()))))
        return false;

    // Private font files need DirectWrite as of Windows 10 1709.
    Com<IDWriteFactory5> modern;
    if (SUCCEEDED(createType(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                             reinterpret_cast<IUnknown **>(modern.Put()))))
    {
        if (IsFile(fontFile))
            LoadFont(modern.Get(), fontFile, fonts, family);
        type.Attach(modern.Detach());
    }
    else if (FAILED(createType(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                               reinterpret_cast<IUnknown **>(type.Put()))))
    {
        return false;
    }

    if (!fonts)
        family = L"Segoe UI";
    return true;
}

D2D1_COLOR_F Colour(unsigned rgb, float alpha)
{
    D2D1_COLOR_F colour;
    colour.r = ((rgb >> 16) & 255) / 255.0f;
    colour.g = ((rgb >> 8) & 255) / 255.0f;
    colour.b = (rgb & 255) / 255.0f;
    colour.a = alpha;
    return colour;
}

unsigned Mix(unsigned from, unsigned to, float amount)
{
    unsigned mixed = 0;
    for (int shift = 0; shift <= 16; shift += 8)
    {
        float const a = static_cast<float>((from >> shift) & 255);
        float const b = static_cast<float>((to >> shift) & 255);
        mixed |= static_cast<unsigned>(a + (b - a) * amount + .5f) << shift;
    }
    return mixed;
}

D2D1_RECT_F Box(float left, float top, float right, float bottom)
{
    D2D1_RECT_F box = { left, top, right, bottom };
    return box;
}

// Where everything is, in real pixels, for one scale. Painting and the
// mouse both read it.
struct Layout
{
    float scale;
    int width;
    int height;
    D2D1_RECT_F cards[kClientCount];
    D2D1_RECT_F close;

    float Px(float logical) const { return floorf(logical * scale + .5f); }

    explicit Layout(float scale_) : scale(scale_)
    {
        width = static_cast<int>(Px(kWidth));
        height = static_cast<int>(Px(kHeight));
        float const margin = Px(kMargin);
        float const gap = Px(kGap);
        float const cardWidth =
            floorf((width - 2 * margin - gap * (kClientCount - 1)) / kClientCount);
        for (int i = 0; i < kClientCount; ++i)
        {
            float const left = margin + i * (cardWidth + gap);
            cards[i] = Box(left, Px(kCardTop), left + cardWidth, Px(kCardBottom));
        }
        float const size = Px(kCloseSize);
        float const right = cards[kClientCount - 1].right + Px(6);
        float const top = Px(kTitleBaseline - 8) - floorf(size / 2);
        close = Box(right - size, top, right, top + size);
    }

    static bool Inside(D2D1_RECT_F const &box, float x, float y)
    {
        return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
    }

    // a card's index, kHitClose or kHitNone
    int Hit(int x, int y) const
    {
        float const fx = static_cast<float>(x);
        float const fy = static_cast<float>(y);
        for (int i = 0; i < kClientCount; ++i)
            if (Inside(cards[i], fx, fy))
                return i;
        return Inside(close, fx, fy) ? kHitClose : kHitNone;
    }
};

// Shapes and text on a render target. Coordinates are real pixels; text
// sizes are logical and scale with the layout.
class Painter
{
public:
    Painter(Graphics &graphics, ID2D1RenderTarget *target, float scale)
        : graphics_(graphics), target_(target), scale_(scale)
    {
        D2D1_COLOR_F const white = Colour(0xFFFFFF, 1);
        target_->CreateSolidColorBrush(&white, 0, brush_.Put());
    }

    bool Good() const { return static_cast<bool>(brush_); }

    void Clear(unsigned rgb)
    {
        D2D1_COLOR_F const colour = Colour(rgb, 1);
        target_->Clear(&colour);
    }

    void Fill(D2D1_RECT_F const &box, float radius, unsigned rgb, float alpha = 1)
    {
        Ink(rgb, alpha);
        if (radius > 0)
        {
            D2D1_ROUNDED_RECT const rounded = { box, radius, radius };
            target_->FillRoundedRectangle(&rounded, brush_.Get());
        }
        else
        {
            target_->FillRectangle(&box, brush_.Get());
        }
    }

    // an outline of this width drawn inside the box
    void Outline(D2D1_RECT_F const &box, float radius, float width, unsigned rgb)
    {
        Ink(rgb, 1);
        float const half = width / 2;
        D2D1_ROUNDED_RECT const rounded = {
            Box(box.left + half, box.top + half, box.right - half, box.bottom - half),
            std::max(radius - half, 0.0f), std::max(radius - half, 0.0f) };
        target_->DrawRoundedRectangle(&rounded, brush_.Get(), width, 0);
    }

    void Line(float x0, float y0, float x1, float y1, float width, unsigned rgb)
    {
        Ink(rgb, 1);
        D2D1_POINT_2F const from = { x0, y0 };
        D2D1_POINT_2F const to = { x1, y1 };
        target_->DrawLine(from, to, brush_.Get(), width, 0);
    }

    float Width(std::wstring const &text, float size, int weight, float tracking = 0)
    {
        Com<IDWriteTextLayout> layout;
        if (!Compose(text, size, weight, tracking, layout))
            return 0;
        DWRITE_TEXT_METRICS metrics = {};
        layout->GetMetrics(&metrics);
        return metrics.widthIncludingTrailingWhitespace;
    }

    // one line, its left end at x and its baseline at baseline
    void Text(std::wstring const &text, float x, float baseline, float size, int weight,
              unsigned rgb, float alpha = 1, float tracking = 0)
    {
        Com<IDWriteTextLayout> layout;
        if (!Compose(text, size, weight, tracking, layout))
            return;
        DWRITE_LINE_METRICS line = {};
        UINT32 count = 0;
        layout->GetLineMetrics(&line, 1, &count);
        Ink(rgb, alpha);
        D2D1_POINT_2F const origin = { floorf(x + .5f),
                                       floorf(baseline + .5f) - line.baseline };
        target_->DrawTextLayout(origin, layout.Get(), brush_.Get(),
                                D2D1_DRAW_TEXT_OPTIONS_NONE);
    }

private:
    void Ink(unsigned rgb, float alpha)
    {
        D2D1_COLOR_F const colour = Colour(rgb, alpha);
        brush_->SetColor(&colour);
    }

    bool Compose(std::wstring const &text, float size, int weight, float tracking,
                 Com<IDWriteTextLayout> &layout)
    {
        Com<IDWriteTextFormat> format;
        float const pixels = size * scale_;
        if (FAILED(graphics_.type->CreateTextFormat(
                graphics_.family.c_str(), graphics_.fonts.Get(),
                static_cast<DWRITE_FONT_WEIGHT>(weight), DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, pixels, L"en-us", format.Put())))
            return false;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        if (FAILED(graphics_.type->CreateTextLayout(
                text.c_str(), static_cast<UINT32>(text.size()), format.Get(), 16384.0f,
                16384.0f, layout.Put())))
            return false;
        if (tracking != 0)
        {
            Com<IDWriteTextLayout1> spaced;
            if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1),
                                                 reinterpret_cast<void **>(spaced.Put()))))
            {
                DWRITE_TEXT_RANGE const all = { 0, static_cast<UINT32>(text.size()) };
                spaced->SetCharacterSpacing(0, tracking * pixels, 0, all);
            }
        }
        return true;
    }

    Graphics &graphics_;
    ID2D1RenderTarget *target_;
    float scale_;
    Com<ID2D1SolidColorBrush> brush_;
};

// A version on a card: one line when it fits, else two, broken where the
// wider line comes out narrowest. An underscore or a space is the place to
// break and is not drawn there; failing those, the break follows a + . or -.
// A version that still does not fit ends in an ellipsis.
std::vector<std::wstring> FitVersion(Painter &painter, std::wstring const &version,
                                     float room, float size, int weight)
{
    std::vector<std::wstring> lines;
    if (version.empty())
        return lines;
    if (painter.Width(version, size, weight) <= room)
    {
        lines.push_back(version);
        return lines;
    }

    for (int pass = 0; pass < 2 && lines.empty(); ++pass)
    {
        float best = 0;
        std::wstring first;
        std::wstring second;
        for (size_t i = 1; i + 1 < version.size(); ++i)
        {
            wchar_t const character = version[i];
            bool const quiet = character == L'_' || character == L' ';
            bool const loud = character == L'+' || character == L'.' || character == L'-';
            if (pass == 0 ? !quiet : !loud)
                continue;
            std::wstring const head = version.substr(0, quiet ? i : i + 1);
            std::wstring const tail = version.substr(i + 1);
            float const wide = std::max(painter.Width(head, size, weight),
                                        painter.Width(tail, size, weight));
            if (wide <= room && (first.empty() || wide < best))
            {
                best = wide;
                first = head;
                second = tail;
            }
        }
        if (!first.empty())
        {
            lines.push_back(first);
            lines.push_back(second);
        }
    }

    if (lines.empty())
    {
        std::wstring cut = version;
        while (cut.size() > 1 && painter.Width(cut + L"\x2026", size, weight) > room)
            cut.resize(cut.size() - 1);
        lines.push_back(cut + L"\x2026");
    }
    return lines;
}

// What the window shows.
struct View
{
    Kit const *kit;
    int selected;       // a card's index or kHitNone
    bool closeHot;      // the pointer is on the close mark
};

void Draw(Painter &painter, Layout const &layout, View const &view)
{
    painter.Clear(kCanvas);

    // the wordmark: lowercase, bold, tight, the mark itself over its lime bar
    float const left = layout.cards[0].left;
    float const baseline = layout.Px(kTitleBaseline);
    std::wstring const lead(kWordmarkLead);
    std::wstring const mark(kWordmark);
    painter.Text(lead + mark, left, baseline, kTitleSize, 700, kText, 1, -.02f);
    float const markLeft = floorf(left + painter.Width(lead, kTitleSize, 700, -.02f) + .5f);
    float const markWidth = floorf(painter.Width(mark, kTitleSize, 700, -.02f) + .5f);
    float const barTop = baseline + layout.Px(9);
    painter.Fill(Box(markLeft, barTop, markLeft + markWidth,
                     barTop + std::max(2.0f, layout.Px(3))), 0, kAccent);

    // the close mark
    D2D1_RECT_F const &close = layout.close;
    if (view.closeHot)
        painter.Fill(close, layout.Px(4), kCard);
    float const centreX = (close.left + close.right) / 2;
    float const centreY = (close.top + close.bottom) / 2;
    float const arm = 5 * layout.scale;
    float const stroke = std::max(1.0f, 1.5f * layout.scale);
    unsigned const closeInk = view.closeHot ? kText : kTextSecondary;
    painter.Line(centreX - arm, centreY - arm, centreX + arm, centreY + arm, stroke, closeInk);
    painter.Line(centreX - arm, centreY + arm, centreX + arm, centreY - arm, stroke, closeInk);

    // the cards
    for (int i = 0; i < kClientCount; ++i)
    {
        Client const &client = view.kit->clients[i];
        D2D1_RECT_F const &card = layout.cards[i];
        float const radius = layout.Px(kCardRadius);
        float const ink = client.ready ? 1.0f : .3f;

        painter.Fill(card, radius, client.ready ? kCard : Mix(kCanvas, kCard, .4f));
        if (client.ready && i == view.selected)
            painter.Outline(card, radius, std::max(1.0f, layout.Px(kOutline)), kAccent);

        float const pad = layout.Px(kCardPad);
        painter.Text(client.name, card.left + pad, card.top + layout.Px(58), kNameSize, 500,
                     kText, ink, -.02f);

        std::vector<std::wstring> const lines = FitVersion(
            painter, client.version, card.right - card.left - 2 * pad, kVersionSize, 400);
        float const pitch = layout.Px(kVersionPitch);
        float line = card.bottom - layout.Px(24) -
                     pitch * (lines.size() > 1 ? lines.size() - 1 : 0);
        for (std::wstring const &text: lines)
        {
            painter.Text(text, card.left + pad, line, kVersionSize, 400, kTextSecondary, ink);
            line += pitch;
        }
    }
}

// Draws the view into a new bitmap of the layout's size.
bool Render(Graphics &graphics, View const &view, float scale, Com<IWICBitmap> &bitmap)
{
    Layout const layout(scale);
    if (FAILED(graphics.images->CreateBitmap(layout.width, layout.height,
                                             GUID_WICPixelFormat32bppPBGRA,
                                             WICBitmapCacheOnLoad, bitmap.Put())))
        return false;

    D2D1_RENDER_TARGET_PROPERTIES properties = {};
    properties.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    properties.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    properties.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    properties.dpiX = 96;
    properties.dpiY = 96;
    Com<ID2D1RenderTarget> target;
    if (FAILED(graphics.shapes->CreateWicBitmapRenderTarget(bitmap.Get(), &properties,
                                                            target.Put())))
        return false;

    target->BeginDraw();
    // greyscale: the same on every panel, and right for a picture file
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    {
        Painter painter(graphics, target.Get(), scale);
        if (painter.Good())
            Draw(painter, layout, view);
    }
    return SUCCEEDED(target->EndDraw());
}

bool SavePng(Graphics &graphics, IWICBitmap *bitmap, std::wstring const &path)
{
    UINT width = 0;
    UINT height = 0;
    Com<IWICStream> stream;
    Com<IWICBitmapEncoder> encoder;
    Com<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(bitmap->GetSize(&width, &height)) &&
           SUCCEEDED(graphics.images->CreateStream(stream.Put())) &&
           SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(graphics.images->CreateEncoder(GUID_ContainerFormatPng, 0,
                                                    encoder.Put())) &&
           SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(frame.Put(), 0)) &&
           SUCCEEDED(frame->Initialize(0)) &&
           SUCCEEDED(frame->SetSize(width, height)) &&
           SUCCEEDED(frame->SetPixelFormat(&format)) &&
           SUCCEEDED(frame->WriteSource(bitmap, 0)) &&
           SUCCEEDED(frame->Commit()) &&
           SUCCEEDED(encoder->Commit());
}

void Blit(HDC device, IWICBitmap *bitmap)
{
    UINT width = 0;
    UINT height = 0;
    if (FAILED(bitmap->GetSize(&width, &height)))
        return;
    WICRect const all = { 0, 0, static_cast<INT>(width), static_cast<INT>(height) };
    Com<IWICBitmapLock> lock;
    UINT size = 0;
    BYTE *pixels = 0;
    if (FAILED(bitmap->Lock(&all, WICBitmapLockRead, lock.Put())) ||
            FAILED(lock->GetDataPointer(&size, &pixels)) || !pixels)
        return;

    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = static_cast<LONG>(width);
    info.bmiHeader.biHeight = -static_cast<LONG>(height);   // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(device, 0, 0, width, height, 0, 0, 0, height, pixels, &info,
                      DIB_RGB_COLORS);
}

// ---------------------------------------------------------------- the window

struct App
{
    Kit *kit;
    std::vector<std::wstring> const *arguments;
    Graphics graphics;
    Com<IWICBitmap> frame;
    bool stale;             // the frame no longer shows the state below
    HWND window;
    UINT dpi;
    int selected;
    bool closeHot;
    int pressed;            // what the mouse button went down on
    bool background;        // a test's window: never takes the keyboard
    POINT firstPointer;     // where the pointer was when the window opened
    bool pointerMoved;
    int result;

    App() : kit(0), arguments(0), stale(true), window(0), dpi(96), selected(kHitNone),
            closeHot(false), pressed(kHitNone), background(false), pointerMoved(false),
            result(0)
    {
        firstPointer.x = firstPointer.y = 0;
    }

    float Scale() const { return dpi / 96.0f; }
};

App *g_app = 0;

UINT MonitorDpi(HMONITOR monitor)
{
    typedef HRESULT (WINAPI *DpiFunction)(HMONITOR, int, UINT *, UINT *);
    static DpiFunction const monitorDpi =
        SystemFunction<DpiFunction>(L"shcore.dll", "GetDpiForMonitor");
    UINT x = 0;
    UINT y = 0;
    if (monitorDpi && SUCCEEDED(monitorDpi(monitor, 0 /* effective */, &x, &y)) && x)
        return x;

    HDC const screen = GetDC(0);
    int const dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(0, screen);
    return dpi > 0 ? static_cast<UINT>(dpi) : 96;
}

UINT WindowDpi(HWND window)
{
    typedef UINT (WINAPI *DpiFunction)(HWND);
    static DpiFunction const windowDpi =
        SystemFunction<DpiFunction>(L"user32.dll", "GetDpiForWindow");
    UINT const dpi = windowDpi ? windowDpi(window) : 0;
    return dpi ? dpi : MonitorDpi(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST));
}

void Redraw(App &app)
{
    app.stale = true;
    InvalidateRect(app.window, 0, FALSE);
}

void Paint(App &app, HDC device)
{
    if (app.stale || !app.frame)
    {
        View const view = { app.kit, app.selected, app.closeHot };
        if (!Render(app.graphics, view, app.Scale(), app.frame))
            app.frame.Reset();
        app.stale = false;
    }
    if (app.frame)
        Blit(device, app.frame.Get());
}

// Looks at the kit again and keeps the selection on a client that is there.
void Refresh(App &app)
{
    for (Client &client: app.kit->clients)
        Probe(client);
    if (app.selected < 0 || !app.kit->clients[app.selected].ready)
        app.selected = FirstSelection(*app.kit);
    Redraw(app);
}

void Select(App &app, int index)
{
    if (index < 0 || index >= kClientCount || !app.kit->clients[index].ready ||
            index == app.selected)
        return;
    app.selected = index;
    Redraw(app);
}

// To the next client that is there, in that direction.
void Step(App &app, int direction)
{
    int index = app.selected;
    if (index < 0)
        index = direction > 0 ? -1 : kClientCount;
    for (index += direction; index >= 0 && index < kClientCount; index += direction)
    {
        if (app.kit->clients[index].ready)
        {
            Select(app, index);
            return;
        }
    }
}

void Start(App &app, int index)
{
    if (index < 0 || index >= kClientCount)
        return;
    Client &client = app.kit->clients[index];
    Probe(client);
    if (!client.ready)      // gone since the window was drawn: show that
    {
        Refresh(app);
        return;
    }

    WriteChoice(*app.kit, client);
    if (StartClient(*app.kit, client, *app.arguments, false, app.window) == 0)
    {
        app.result = 0;
        DestroyWindow(app.window);
    }
    else
    {
        Refresh(app);
    }
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    App *const app = g_app;
    if (!app || (app->window && app->window != window))
        return DefWindowProcW(window, message, wParam, lParam);

    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT paint;
        HDC const device = BeginPaint(window, &paint);
        Paint(*app, device);
        EndPaint(window, &paint);
        return 0;
    }

    case WM_PRINTCLIENT:
        Paint(*app, reinterpret_cast<HDC>(wParam));
        return 0;

    case WM_NCHITTEST:
    {
        // no frame: the window is dragged by its background
        POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ScreenToClient(window, &point);
        return Layout(app->Scale()).Hit(point.x, point.y) == kHitNone ? HTCAPTION
                                                                      : HTCLIENT;
    }

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT)
        {
            POINT point;
            GetCursorPos(&point);
            ScreenToClient(window, &point);
            int const hit = Layout(app->Scale()).Hit(point.x, point.y);
            bool const active =
                hit == kHitClose || (hit >= 0 && app->kit->clients[hit].ready);
            SetCursor(LoadCursorW(0, active ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE:
    {
        POINT const point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (!app->pointerMoved)
        {
            // A window that opens under the pointer is told so at once.
            // That is not the player pointing at a card.
            POINT screen = point;
            ClientToScreen(window, &screen);
            if (screen.x == app->firstPointer.x && screen.y == app->firstPointer.y)
                return 0;
            app->pointerMoved = true;
        }

        int const hit = Layout(app->Scale()).Hit(point.x, point.y);
        Select(*app, hit);
        if ((hit == kHitClose) != app->closeHot)
        {
            app->closeHot = hit == kHitClose;
            Redraw(*app);
        }
        TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, window, 0 };
        TrackMouseEvent(&track);
        return 0;
    }

    case WM_MOUSELEAVE:
        if (app->closeHot)
        {
            app->closeHot = false;
            Redraw(*app);
        }
        return 0;

    case WM_LBUTTONDOWN:
        app->pointerMoved = true;
        app->pressed = Layout(app->Scale()).Hit(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        Select(*app, app->pressed);
        return 0;

    case WM_LBUTTONUP:
    {
        int const hit = Layout(app->Scale()).Hit(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        int const pressed = app->pressed;
        app->pressed = kHitNone;
        if (hit != pressed)
            return 0;
        if (hit == kHitClose)
            DestroyWindow(window);
        else if (hit >= 0 && app->kit->clients[hit].ready)
            Start(*app, hit);
        return 0;
    }

    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_LEFT:
        case 'A':
            Step(*app, -1);
            return 0;
        case VK_RIGHT:
        case 'D':
            Step(*app, 1);
            return 0;
        case VK_RETURN:
        case VK_SPACE:
            if (!(lParam & (1 << 30)))      // not while the key is held
                Start(*app, app->selected);
            return 0;
        case VK_ESCAPE:
            DestroyWindow(window);
            return 0;
        }
        break;

    case WM_DPICHANGED:
    {
        app->dpi = HIWORD(wParam);
        RECT const *const place = reinterpret_cast<RECT const *>(lParam);
        Layout const layout(app->Scale());
        SetWindowPos(window, 0, place->left, place->top, layout.width, layout.height,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Redraw(*app);
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

int RunWindow(HINSTANCE instance, Kit &kit, std::vector<std::wstring> const &arguments)
{
    App app;
    app.kit = &kit;
    app.arguments = &arguments;
    app.selected = FirstSelection(kit);
    if (!app.graphics.Start(kit.root + L"\\fonts\\SpaceGrotesk.ttf"))
        return Fail(0, L"Could not draw the client selector.", ERROR_GEN_FAILURE, false);
    g_app = &app;

    WNDCLASSEXW windowClass = {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    windowClass.hIconSm = windowClass.hIcon;
    windowClass.hCursor = LoadCursorW(0, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass))
        return Fail(0, L"Could not open the client selector.", GetLastError(), true);

    // Centred on the monitor the pointer is on. A test's window goes where
    // the test says and never takes the keyboard.
    app.background = InBackground();

    GetCursorPos(&app.firstPointer);
    POINT anchor = app.firstPointer;
    bool placed = false;
    if (app.background)
    {
        wchar_t value[64] = {};
        DWORD const length = GetEnvironmentVariableW(L"SDL_VIDEO_WINDOW_POS", value, 64);
        wchar_t *end = 0;
        if (length > 0 && length < 64)
        {
            long const x = wcstol(value, &end, 10);
            if (end != value && *end == L',')
            {
                wchar_t const *const second = end + 1;
                long const y = wcstol(second, &end, 10);
                if (end != second)
                {
                    anchor.x = x;
                    anchor.y = y;
                    placed = true;
                }
            }
        }
    }

    HMONITOR const monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    app.dpi = MonitorDpi(monitor);
    Layout const layout(app.Scale());
    int x = anchor.x;
    int y = anchor.y;
    if (!placed)
    {
        MONITORINFO info = {};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(monitor, &info);
        x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - layout.width) / 2;
        y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - layout.height) / 2;
    }

    DWORD const style = WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX;
    DWORD const extended = app.background ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0;
    HWND const window = CreateWindowExW(extended, kWindowClass, kTitle, style, x, y,
                                        layout.width, layout.height, 0, 0, instance, 0);
    if (!window)
        return Fail(0, L"Could not open the client selector.", GetLastError(), true);
    app.window = window;

    // Windows may put the window on another scale than its monitor's.
    UINT const actual = WindowDpi(window);
    if (actual != app.dpi)
    {
        app.dpi = actual;
        Layout const sized(app.Scale());
        if (!placed)
        {
            x += (layout.width - sized.width) / 2;
            y += (layout.height - sized.height) / 2;
        }
        SetWindowPos(window, 0, x, y, sized.width, sized.height,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // Windows 11 rounds the corners and draws the edge; older ones ignore this.
    typedef HRESULT (WINAPI *AttributeFunction)(HWND, DWORD, LPCVOID, DWORD);
    if (AttributeFunction const setAttribute =
            SystemFunction<AttributeFunction>(L"dwmapi.dll", "DwmSetWindowAttribute"))
    {
        DWORD const round = 2;                      // DWMWCP_ROUND
        COLORREF const edge = RGB(0x3D, 0x3E, 0x3F);
        setAttribute(window, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
        setAttribute(window, 34 /* DWMWA_BORDER_COLOR */, &edge, sizeof(edge));
    }

    ShowWindow(window, app.background ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
    UpdateWindow(window);
    if (!app.background)
        SetForegroundWindow(window);

    MSG message;
    while (GetMessageW(&message, 0, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    g_app = 0;
    return app.result;
}

int RenderFile(Kit const &kit, int selected, UINT dpi, std::wstring const &path)
{
    Graphics graphics;
    Com<IWICBitmap> bitmap;
    View const view = { &kit, selected, false };
    if (!graphics.Start(kit.root + L"\\fonts\\SpaceGrotesk.ttf") ||
            !Render(graphics, view, dpi / 96.0f, bitmap))
        return Fail(0, L"Could not draw the client selector.", ERROR_GEN_FAILURE, false);
    if (!SavePng(graphics, bitmap.Get(), path))
        return Fail(0, L"Could not write the picture.\n\n" + path, ERROR_WRITE_FAULT, false);
    return 0;
}

// Everything after the command line is read; COM is up.
int Run(HINSTANCE instance, Kit &kit, bool named, int index, bool check,
        std::wstring const &picture, UINT pictureDpi,
        std::vector<std::wstring> const &passed)
{
    if (!picture.empty())
    {
        int selected = FirstSelection(kit);
        if (named)
            selected = kit.clients[index].ready ? index : kHitNone;
        return RenderFile(kit, selected, pictureDpi, picture);
    }

    if (check)
    {
        int result = 0;
        for (int i = 0; i < kClientCount; ++i)
        {
            if (named && i != index)
                continue;
            int const one = StartClient(kit, kit.clients[i], passed, true, 0);
            if (one && !result)
                result = one;
        }
        return result;
    }

    if (named)
        return StartClient(kit, kit.clients[index], passed, false, 0);
    return RunWindow(instance, kit, passed);
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int)
{
    // Libraries that Windows loads later by name (themes, text services)
    // come from the system folder, never from the folder of this program.
    typedef BOOL (WINAPI *DirectoriesFunction)(DWORD);
    if (DirectoriesFunction const setDirectories = reinterpret_cast<DirectoriesFunction>(
            reinterpret_cast<void (*)(void)>(GetProcAddress(
                GetModuleHandleW(L"kernel32.dll"), "SetDefaultDllDirectories"))))
        setDirectories(0x00000800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);

    int argumentCount = 0;
    LPWSTR *const arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (!arguments)
        return Fail(0, L"Could not read the command line.", GetLastError(), true);

    // This program's own options; the rest is the game's.
    std::wstring wanted;
    std::wstring picture;
    UINT pictureDpi = 96;
    bool named = false;
    bool check = false;
    bool nameless = false;
    std::vector<std::wstring> passed;
    for (int i = 1; i < argumentCount; ++i)
    {
        std::wstring const argument(arguments[i]);
        bool const last = i + 1 >= argumentCount;
        if (argument == L"--client")
        {
            named = true;
            if (last)
                nameless = true;
            else
                wanted = arguments[++i];
        }
        else if (argument.compare(0, 9, L"--client=") == 0)
        {
            named = true;
            wanted = argument.substr(9);
        }
        else if (argument == L"--render" && !last)
        {
            picture = arguments[++i];
        }
        else if (argument == L"--render-dpi" && !last)
        {
            long const dpi = wcstol(arguments[++i], 0, 10);
            pictureDpi = static_cast<UINT>(std::min(std::max(dpi, 48L), 960L));
        }
        else
        {
            if (argument == L"--rcl-check-install")
                check = true;
            passed.push_back(argument);
        }
    }
    LocalFree(arguments);
    g_quiet = check || !picture.empty() || InBackground();

    DWORD error = ERROR_SUCCESS;
    std::wstring programPath;
    if (!ModulePath(programPath, error))
        return Fail(0, L"Could not locate the client selector.", error, true);
    std::wstring::size_type const separator = programPath.find_last_of(L"\\/");
    if (separator == std::wstring::npos)
        return Fail(0, L"Could not locate the kit folder.", ERROR_BAD_PATHNAME, true);
    std::wstring root = programPath.substr(0, separator);
    // C:\file.exe and \\?\C:\file.exe otherwise produce drive-relative C:.
    if (!root.empty() && root[root.size() - 1] == L':')
        root += L'\\';

    Kit kit = OpenKit(root);

    int index = kHitNone;
    if (named)
    {
        index = FindClient(kit, wanted);
        if (nameless || index < 0)
            return Fail(0, (nameless ? std::wstring(L"--client needs a name.")
                                     : L"There is no client named \"" + wanted + L"\".") +
                               L"\n\nThis kit has " + ClientNames(kit) + L".",
                        ERROR_INVALID_PARAMETER, false);
    }

    bool const com = SUCCEEDED(CoInitializeEx(0, COINIT_APARTMENTTHREADED));
    int const result = Run(instance, kit, named, index, check, picture, pictureDpi, passed);
    if (com)
        CoUninitialize();
    return result;
}
