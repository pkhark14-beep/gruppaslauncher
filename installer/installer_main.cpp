#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <gdiplus.h>
#include <zlib.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {

constexpr int kWinW = 740;
constexpr int kWinH = 490;
constexpr int kHeaderH = 48;
constexpr int kEditPathId = 1001;
constexpr int kPayloadResId = 101;

constexpr UINT WM_APP_PROGRESS = WM_APP + 1;
constexpr UINT WM_APP_DONE = WM_APP + 2;

enum class PageState {
    Ready,
    Installing,
    Done,
    Error,
    UninstallConfirm,
    Uninstalling,
    Uninstalled
};

struct ProgressPayload {
    int percent;
    std::wstring status;
};

struct AppState {
    HWND hwnd = nullptr;
    HWND editPath = nullptr;
    HBRUSH editBrush = nullptr;
    HFONT editFont = nullptr;
    HICON appIconLarge = nullptr;
    HICON appIconSmall = nullptr;

    PageState page = PageState::Ready;
    std::wstring installDir;
    std::wstring statusText = L"Готово к установке";
    std::wstring errorText;
    int progressPercent = 0;

    bool optDesktopShortcut = true;
    bool optStartMenuShortcut = true;
    bool optLaunchAfter = true;
    bool optUninstComponents = true;
    bool optUninstInstances = false;
    bool uninstallMode = false;
    std::wstring uninstallTargetDir;

    int hoverId = 0; // 1=close, 2=min, 3=browse, 4=install, 5=launch/done, 6=cancel/close2, 10=chk1, 11=chk2, 12=chk3, 20=uchk1, 21=uchk2
    std::atomic<bool> workerRunning{false};
};

AppState g_app;

// Hit rectangles
const RECT kRcCloseBtn = {kWinW - 44, 10, kWinW - 12, 38};
const RECT kRcMinBtn = {kWinW - 80, 10, kWinW - 48, 38};
const RECT kRcBrowseBtn = {kWinW - 140, 206, kWinW - 36, 240};
const RECT kRcChkDesktop = {40, 278, 380, 306};
const RECT kRcChkStartMenu = {40, 314, 380, 342};
const RECT kRcChkLaunch = {40, 350, 380, 378};
const RECT kRcChkUninstComp = {40, 308, kWinW - 56, 336};
const RECT kRcChkUninstInst = {40, 344, kWinW - 56, 372};
const RECT kRcPrimaryBtn = {kWinW - 226, kWinH - 68, kWinW - 32, kWinH - 24};
const RECT kRcSecondaryBtn = {kWinW - 372, kWinH - 68, kWinW - 240, kWinH - 24};

std::wstring Utf8ToWide(const std::string &s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (n <= 0) return L"";
        std::wstring out(n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
        return out;
    }
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

void CreateDirectoryRecursive(const std::wstring &dir) {
    if (dir.empty()) return;
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
}

std::wstring GetDefaultInstallDir() {
    wchar_t *localAppData = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        base = localAppData;
        CoTaskMemFree(localAppData);
    } else {
        wchar_t buf[MAX_PATH] = {};
        GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
        base = buf;
    }
    if (!base.empty() && base.back() != L'\\') base += L'\\';
    return base + L"GruppasLauncher";
}

void KillRunningLauncher() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"appGruppasLauncher.exe") == 0 ||
                _wcsicmp(pe.szExeFile, L"updater.exe") == 0) {
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    WaitForSingleObject(hProc, 3000);
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

bool CreateShortcut(const std::wstring &lnkPath, const std::wstring &targetExe, const std::wstring &workDir, const std::wstring &desc, const std::wstring &args = L"") {
    size_t slash = lnkPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirectoryRecursive(lnkPath.substr(0, slash));
    }
    IShellLinkW *psl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&psl));
    if (FAILED(hr) || !psl) return false;
    psl->SetPath(targetExe.c_str());
    psl->SetWorkingDirectory(workDir.c_str());
    psl->SetDescription(desc.c_str());
    psl->SetIconLocation(targetExe.c_str(), 0);
    if (!args.empty()) {
        psl->SetArguments(args.c_str());
    }
    IPersistFile *ppf = nullptr;
    hr = psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&ppf));
    bool ok = false;
    if (SUCCEEDED(hr) && ppf) {
        ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

std::wstring GetKnownFolder(REFKNOWNFOLDERID id) {
    wchar_t *p = nullptr;
    std::wstring res;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        res = p;
        CoTaskMemFree(p);
    }
    return res;
}

uint16_t ReadU16(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadU32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void PostProgress(int percent, const std::wstring &status) {
    auto *p = new ProgressPayload{percent, status};
    if (!PostMessageW(g_app.hwnd, WM_APP_PROGRESS, 0, reinterpret_cast<LPARAM>(p))) {
        delete p;
    }
}

void PostDone(bool ok, const std::wstring &err = L"") {
    auto *p = new std::wstring(err);
    if (!PostMessageW(g_app.hwnd, WM_APP_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(p))) {
        delete p;
    }
}

bool ExtractEmbeddedZip(const std::wstring &destRoot, std::wstring &errOut) {
    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadResId), RT_RCDATA);
    if (!hRes) {
        errOut = L"Не найден встроенный пакет файлов установки.";
        return false;
    }
    DWORD size = SizeofResource(nullptr, hRes);
    HGLOBAL hData = LoadResource(nullptr, hRes);
    const uint8_t *data = hData ? static_cast<const uint8_t *>(LockResource(hData)) : nullptr;
    if (!data || size < 22) {
        errOut = L"Повреждены ресурсы установщика.";
        return false;
    }

    // Find End of Central Directory (0x06054b50)
    int64_t eocdOffset = -1;
    int64_t minSearch = (size > 65557) ? static_cast<int64_t>(size) - 65557 : 0;
    for (int64_t i = static_cast<int64_t>(size) - 22; i >= minSearch; --i) {
        if (ReadU32(data + i) == 0x06054b50u) {
            eocdOffset = i;
            break;
        }
    }
    if (eocdOffset < 0) {
        errOut = L"Не удалось прочитать оглавление архива.";
        return false;
    }

    uint16_t entryCount = ReadU16(data + eocdOffset + 10);
    uint32_t cdOffset = ReadU32(data + eocdOffset + 16);
    if (cdOffset >= size) {
        errOut = L"Некорректное смещение каталога архива.";
        return false;
    }

    struct ZipEntry {
        std::wstring relPath;
        uint16_t method;
        uint32_t compSize;
        uint32_t uncompSize;
        uint32_t localOffset;
        bool isDir;
    };

    std::vector<ZipEntry> entries;
    entries.reserve(entryCount);
    size_t pos = cdOffset;
    for (uint16_t i = 0; i < entryCount; ++i) {
        if (pos + 46 > size || ReadU32(data + pos) != 0x02014b50u) {
            errOut = L"Повреждена запись в каталоге архива.";
            return false;
        }
        uint16_t method = ReadU16(data + pos + 10);
        uint32_t compSize = ReadU32(data + pos + 20);
        uint32_t uncompSize = ReadU32(data + pos + 24);
        uint16_t nameLen = ReadU16(data + pos + 28);
        uint16_t extraLen = ReadU16(data + pos + 30);
        uint16_t commentLen = ReadU16(data + pos + 32);
        uint32_t localOffset = ReadU32(data + pos + 42);
        if (pos + 46 + nameLen > size) break;

        std::string utfName(reinterpret_cast<const char *>(data + pos + 46), nameLen);
        pos += 46 + nameLen + extraLen + commentLen;

        bool isDir = !utfName.empty() && (utfName.back() == '/' || utfName.back() == '\\');
        std::wstring wRel = Utf8ToWide(utfName);
        for (wchar_t &ch : wRel) {
            if (ch == L'/') ch = L'\\';
        }
        // Basic zip-slip guard
        if (wRel.find(L"..") != std::wstring::npos || (!wRel.empty() && wRel[0] == L'\\')) {
            continue;
        }
        entries.push_back({wRel, method, compSize, uncompSize, localOffset, isDir});
    }

    CreateDirectoryRecursive(destRoot);
    std::wstring cleanRoot = destRoot;
    if (!cleanRoot.empty() && cleanRoot.back() != L'\\') cleanRoot += L'\\';

    const size_t total = entries.size();
    std::vector<uint8_t> outBuf;
    for (size_t i = 0; i < total; ++i) {
        const ZipEntry &e = entries[i];
        std::wstring fullPath = cleanRoot + e.relPath;
        if (e.isDir) {
            CreateDirectoryRecursive(fullPath);
            continue;
        }

        size_t slash = fullPath.find_last_of(L'\\');
        if (slash != std::wstring::npos) {
            CreateDirectoryRecursive(fullPath.substr(0, slash));
        }

        if (e.localOffset + 30 > size || ReadU32(data + e.localOffset) != 0x04034b50u) {
            errOut = L"Ошибка заголовка файла: " + e.relPath;
            return false;
        }
        uint16_t lNameLen = ReadU16(data + e.localOffset + 26);
        uint16_t lExtraLen = ReadU16(data + e.localOffset + 28);
        size_t payloadOff = static_cast<size_t>(e.localOffset) + 30 + lNameLen + lExtraLen;
        if (payloadOff + e.compSize > size) {
            errOut = L"Выход за границы архива: " + e.relPath;
            return false;
        }

        const uint8_t *srcPtr = data + payloadOff;
        outBuf.resize(e.uncompSize);

        if (e.method == 0) {
            if (e.compSize != e.uncompSize) {
                errOut = L"Несовпадение размера файла: " + e.relPath;
                return false;
            }
            if (e.uncompSize > 0) std::memcpy(outBuf.data(), srcPtr, e.uncompSize);
        } else if (e.method == 8) {
            z_stream zs = {};
            zs.next_in = const_cast<Bytef *>(srcPtr);
            zs.avail_in = e.compSize;
            zs.next_out = outBuf.empty() ? nullptr : outBuf.data();
            zs.avail_out = e.uncompSize;
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
                errOut = L"Ошибка инициализации распаковки: " + e.relPath;
                return false;
            }
            int zret = Z_OK;
            if (e.uncompSize > 0) {
                zret = inflate(&zs, Z_FINISH);
            } else {
                zret = Z_STREAM_END;
            }
            inflateEnd(&zs);
            if (zret != Z_STREAM_END && zret != Z_OK) {
                errOut = L"Ошибка распаковки файла: " + e.relPath;
                return false;
            }
        } else {
            errOut = L"Неподдерживаемый метод сжатия для: " + e.relPath;
            return false;
        }

        HANDLE hf = CreateFileW(fullPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf == INVALID_HANDLE_VALUE) {
            errOut = L"Не удалось записать файл (возможно, программа запущена): " + e.relPath;
            return false;
        }
        DWORD written = 0;
        BOOL writeOk = TRUE;
        if (!outBuf.empty()) {
            writeOk = WriteFile(hf, outBuf.data(), static_cast<DWORD>(outBuf.size()), &written, nullptr);
        }
        CloseHandle(hf);
        if (!writeOk || written != outBuf.size()) {
            errOut = L"Ошибка записи файла на диск: " + e.relPath;
            return false;
        }

        if (i % 3 == 0 || i + 1 == total) {
            int pct = static_cast<int>((i + 1) * 90 / (total > 0 ? total : 1));
            std::wstring shortName = e.relPath;
            size_t ls = shortName.find_last_of(L'\\');
            if (ls != std::wstring::npos) shortName = shortName.substr(ls + 1);
            PostProgress(pct, L"Распаковка: " + shortName);
        }
    }
    return true;
}

void RunInstallWorker(std::wstring destDir, bool mkDesktop, bool mkStartMenu) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    PostProgress(2, L"Подготовка папки установки...");
    KillRunningLauncher();

    std::wstring err;
    if (!ExtractEmbeddedZip(destDir, err)) {
        CoUninitialize();
        PostDone(false, err);
        return;
    }

    std::wstring cleanDir = destDir;
    while (!cleanDir.empty() && (cleanDir.back() == L'\\' || cleanDir.back() == L'/')) cleanDir.pop_back();
    std::wstring exePath = cleanDir + L"\\appGruppasLauncher.exe";
    std::wstring uninstPath = cleanDir + L"\\Uninstall.exe";

    PostProgress(93, L"Регистрация деинсталлятора...");
    wchar_t selfPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    CopyFileW(selfPath, uninstPath.c_str(), FALSE);

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\GruppasLauncher",
                        0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        auto setStr = [&](const wchar_t *name, const std::wstring &val) {
            RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(val.c_str()),
                           static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
        };
        setStr(L"DisplayName", L"Gruppas RP Launcher");
        setStr(L"DisplayVersion", L"1.3.0");
        setStr(L"Publisher", L"Gruppas Community");
        setStr(L"InstallLocation", cleanDir);
        setStr(L"DisplayIcon", exePath);
        setStr(L"UninstallString", L"\"" + uninstPath + L"\" --uninstall");
        DWORD noModify = 1;
        RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&noModify), sizeof(noModify));
        RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&noModify), sizeof(noModify));
        RegCloseKey(hKey);
    }

    PostProgress(96, L"Создание ярлыков...");
    if (mkDesktop) {
        std::wstring desk = GetKnownFolder(FOLDERID_Desktop);
        if (!desk.empty()) {
            CreateShortcut(desk + L"\\Gruppas RP Launcher.lnk", exePath, cleanDir, L"Gruppas RP Launcher 1.3.0");
        }
    }
    if (mkStartMenu) {
        std::wstring progs = GetKnownFolder(FOLDERID_Programs);
        if (!progs.empty()) {
            CreateShortcut(progs + L"\\Gruppas RP Launcher\\Gruppas RP Launcher.lnk", exePath, cleanDir, L"Gruppas RP Launcher 1.3.0");
            CreateShortcut(progs + L"\\Gruppas RP Launcher\\Удалить Gruppas RP Launcher.lnk", uninstPath, cleanDir, L"Удалить Gruppas RP Launcher", L"--uninstall");
        }
    }

    PostProgress(100, L"Установка завершена!");
    CoUninitialize();
    PostDone(true);
}

void DeleteDirectoryContentsExceptSelf(const std::wstring &dir, const std::wstring &selfLower) {
    std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd = {};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            DeleteDirectoryContentsExceptSelf(full, selfLower);
            RemoveDirectoryW(full.c_str());
        } else {
            std::wstring fullLow = full;
            CharLowerW(&fullLow[0]);
            if (fullLow != selfLower) {
                DeleteFileW(full.c_str());
            }
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

void RecursiveDeleteDir(const std::wstring &dir) {
    if (dir.empty()) return;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return;
    std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd = {};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring full = dir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RecursiveDeleteDir(full);
            } else {
                SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryW(dir.c_str());
}

void RunUninstallWorker(std::wstring targetDir, bool removeComponents, bool removeInstances) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    PostProgress(10, L"Завершение работы лаунчера...");
    KillRunningLauncher();

    PostProgress(28, L"Удаление ярлыков...");
    std::wstring desk = GetKnownFolder(FOLDERID_Desktop);
    if (!desk.empty()) DeleteFileW((desk + L"\\Gruppas RP Launcher.lnk").c_str());
    std::wstring progs = GetKnownFolder(FOLDERID_Programs);
    if (!progs.empty()) {
        std::wstring smDir = progs + L"\\Gruppas RP Launcher";
        DeleteFileW((smDir + L"\\Gruppas RP Launcher.lnk").c_str());
        DeleteFileW((smDir + L"\\Удалить Gruppas RP Launcher.lnk").c_str());
        RemoveDirectoryW(smDir.c_str());
    }

    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\GruppasLauncher");

    std::wstring roaming = GetKnownFolder(FOLDERID_RoamingAppData);
    if (removeComponents && !roaming.empty()) {
        PostProgress(48, L"Удаление встроенных компонентов (.gruppaslauncher)...");
        RecursiveDeleteDir(roaming + L"\\.gruppaslauncher");
        RecursiveDeleteDir(roaming + L"\\appGruppasLauncher\\skin_cache");
    }
    if (removeInstances) {
        PostProgress(65, L"Удаление сборок, настроек и реестра...");
        if (!roaming.empty()) {
            RecursiveDeleteDir(roaming + L"\\appGruppasLauncher");
        }
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\GruppasCommunity");
    }

    PostProgress(82, L"Удаление файлов программы...");
    wchar_t selfPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::wstring selfLower = selfPath;
    CharLowerW(&selfLower[0]);
    if (!targetDir.empty()) {
        DeleteDirectoryContentsExceptSelf(targetDir, selfLower);
    }

    PostProgress(100, L"Gruppas RP Launcher удалён.");
    CoUninitialize();
    PostDone(true);
}

void DrawRoundRect(Gdiplus::Graphics &g, const Gdiplus::RectF &rc, float radius, const Gdiplus::Brush *fill, const Gdiplus::Pen *stroke = nullptr) {
    Gdiplus::GraphicsPath path;
    float d = radius * 2.0f;
    path.AddArc(rc.X, rc.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rc.GetRight() - d, rc.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rc.GetRight() - d, rc.GetBottom() - d, d, d, 0.0f, 90.0f);
    path.AddArc(rc.X, rc.GetBottom() - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
    if (fill) g.FillPath(fill, &path);
    if (stroke) g.DrawPath(stroke, &path);
}

void DrawLauncherCheckbox(Gdiplus::Graphics &g, const RECT &rc, bool checked, bool hovered, const wchar_t *label, const Gdiplus::Font &font) {
    Gdiplus::SolidBrush switchBg(checked ? Gdiplus::Color(255, 104, 39, 176) : Gdiplus::Color(255, 37, 42, 52));
    Gdiplus::Pen switchBorder(checked ? Gdiplus::Color(255, 217, 128, 250) : (hovered ? Gdiplus::Color(255, 124, 58, 237) : Gdiplus::Color(255, 40, 45, 55)), 1.0f);
    Gdiplus::RectF trackRc(static_cast<float>(rc.left), static_cast<float>(rc.top + 3), 42.0f, 22.0f);
    DrawRoundRect(g, trackRc, 11.0f, &switchBg, &switchBorder);

    Gdiplus::SolidBrush knobBrush(Gdiplus::Color(255, 255, 255, 255));
    float knobX = checked ? (trackRc.GetRight() - 20.0f) : (trackRc.X + 2.0f);
    g.FillEllipse(&knobBrush, knobX, trackRc.Y + 2.0f, 18.0f, 18.0f);

    Gdiplus::SolidBrush txtBrush(Gdiplus::Color(255, 255, 255, 255));
    Gdiplus::StringFormat sf;
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::RectF txtRc(static_cast<float>(rc.left + 54), static_cast<float>(rc.top), static_cast<float>(rc.right - rc.left - 54), static_cast<float>(rc.bottom - rc.top));
    g.DrawString(label, -1, &font, txtRc, &sf, &txtBrush);
}

void RenderUI(HDC hdc) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    const Gdiplus::Color bgCol(255, 15, 17, 21);          // #0F1115
    const Gdiplus::Color panelCol(255, 20, 23, 30);       // #14171E
    const Gdiplus::Color cardCol(255, 24, 28, 36);        // #181C24
    const Gdiplus::Color inputCol(255, 33, 38, 49);       // #212631
    const Gdiplus::Color borderCol(255, 40, 45, 55);      // #282D37
    const Gdiplus::Color accentCol(255, 104, 39, 176);    // #6827B0
    const Gdiplus::Color accentVivid(255, 124, 58, 237);  // #7C3AED
    const Gdiplus::Color accentLight(255, 217, 128, 250); // #D980FA
    const Gdiplus::Color subTextCol(255, 116, 125, 140);  // #747D8C

    g.Clear(bgCol);

    // Header bar
    Gdiplus::SolidBrush panelBrush(panelCol);
    g.FillRectangle(&panelBrush, 0, 0, kWinW, kHeaderH);

    // Bottom header divider
    Gdiplus::Pen borderPen(borderCol, 1.0f);
    g.DrawLine(&borderPen, 0, kHeaderH, kWinW, kHeaderH);

    // Draw app icon in header
    if (g_app.appIconSmall) {
        DrawIconEx(hdc, 16, 12, g_app.appIconSmall, 24, 24, 0, nullptr, DI_NORMAL);
    }

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font titleFont(&ff, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font h1Font(&ff, 21.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font bodyFont(&ff, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font boldBtnFont(&ff, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font smallFont(&ff, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 255, 255, 255));
    Gdiplus::SolidBrush subBrush(subTextCol);
    Gdiplus::SolidBrush accentBrush(accentCol);
    Gdiplus::SolidBrush accentLightBrush(accentLight);

    Gdiplus::StringFormat sfVC;
    sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::StringFormat sfCenter;
    sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    g.DrawString(L"Gruppas RP Launcher", -1, &titleFont, Gdiplus::RectF(48, 0, 175, kHeaderH), &sfVC, &whiteBrush);

    // Version badge pill
    Gdiplus::RectF badgeRc(224, 13, 52, 22);
    Gdiplus::SolidBrush badgeBg(Gdiplus::Color(48, 124, 58, 237));
    Gdiplus::Pen badgeBorder(accentVivid, 1.0f);
    DrawRoundRect(g, badgeRc, 11.0f, &badgeBg, &badgeBorder);
    g.DrawString(L"v1.3.0", -1, &smallFont, badgeRc, &sfCenter, &accentLightBrush);

    // Min & Close buttons
    auto drawSysBtn = [&](const RECT &rc, const wchar_t *glyph, bool hovered, bool danger) {
        Gdiplus::RectF r(static_cast<float>(rc.left), static_cast<float>(rc.top), static_cast<float>(rc.right - rc.left), static_cast<float>(rc.bottom - rc.top));
        Gdiplus::SolidBrush b(hovered ? (danger ? Gdiplus::Color(255, 232, 65, 24) : Gdiplus::Color(255, 37, 42, 52)) : Gdiplus::Color(0, 0, 0, 0));
        if (hovered) DrawRoundRect(g, r, 7.0f, &b);
        Gdiplus::SolidBrush tc(hovered ? Gdiplus::Color(255, 255, 255, 255) : subTextCol);
        g.DrawString(glyph, -1, &boldBtnFont, r, &sfCenter, &tc);
    };
    drawSysBtn(kRcMinBtn, L"—", g_app.hoverId == 2, false);
    drawSysBtn(kRcCloseBtn, L"✕", g_app.hoverId == 1, true);

    // Banner Card
    Gdiplus::SolidBrush cardBrush(cardCol);
    Gdiplus::RectF bannerRc(24, 66, kWinW - 48, 96);
    DrawRoundRect(g, bannerRc, 14.0f, &cardBrush, &borderPen);

    // Purple vertical accent bar inside banner
    Gdiplus::LinearGradientBrush accentGrad(Gdiplus::PointF(24, 66), Gdiplus::PointF(24, 162), accentVivid, accentLight);
    Gdiplus::RectF accentStrip(24, 78, 4, 72);
    DrawRoundRect(g, accentStrip, 2.0f, &accentGrad);

    // Large Icon circle
    Gdiplus::RectF iconBox(44, 84, 60, 60);
    Gdiplus::SolidBrush iconBg(Gdiplus::Color(38, 124, 58, 237));
    DrawRoundRect(g, iconBox, 14.0f, &iconBg, &badgeBorder);
    if (g_app.appIconLarge) {
        DrawIconEx(hdc, 54, 94, g_app.appIconLarge, 40, 40, 0, nullptr, DI_NORMAL);
    }

    const wchar_t *bannerTitle = g_app.uninstallMode ? L"Удаление Gruppas RP Launcher 1.3.0" : L"Установка Gruppas RP Launcher 1.3.0";
    const wchar_t *bannerSub = g_app.uninstallMode
        ? L"Мастер полного удаления лаунчера, ярлыков и встроенных компонентов с компьютера."
        : L"Версии Minecraft, библиотеки и нужная Java (8 / 17 / 21 / 25) загружаются автоматически из сети.";

    g.DrawString(bannerTitle, -1, &h1Font, Gdiplus::RectF(120, 82, kWinW - 160, 30), &sfVC, &whiteBrush);
    g.DrawString(bannerSub, -1, &bodyFont, Gdiplus::RectF(120, 114, kWinW - 164, 38), nullptr, &subBrush);

    if (g_app.page == PageState::Ready) {
        // Install path card
        Gdiplus::RectF pathCard(24, 178, kWinW - 48, 76);
        DrawRoundRect(g, pathCard, 12.0f, &cardBrush, &borderPen);
        g.DrawString(L"Папка установки", -1, &smallFont, Gdiplus::RectF(40, 184, 200, 18), &sfVC, &subBrush);

        // Input box outline behind EDIT control
        Gdiplus::SolidBrush inBrush(inputCol);
        Gdiplus::RectF inRc(38, 206, kWinW - 190, 34);
        DrawRoundRect(g, inRc, 8.0f, &inBrush, &borderPen);

        // Browse button
        Gdiplus::RectF brRc(static_cast<float>(kRcBrowseBtn.left), static_cast<float>(kRcBrowseBtn.top), static_cast<float>(kRcBrowseBtn.right - kRcBrowseBtn.left), static_cast<float>(kRcBrowseBtn.bottom - kRcBrowseBtn.top));
        Gdiplus::SolidBrush brBg(g_app.hoverId == 3 ? Gdiplus::Color(255, 42, 49, 62) : inputCol);
        Gdiplus::Pen brPen(g_app.hoverId == 3 ? accentVivid : borderCol, 1.0f);
        DrawRoundRect(g, brRc, 8.0f, &brBg, &brPen);
        g.DrawString(L"Обзор...", -1, &bodyFont, brRc, &sfCenter, &whiteBrush);

        // Options Card
        Gdiplus::RectF optCard(24, 266, kWinW - 48, 126);
        DrawRoundRect(g, optCard, 12.0f, &cardBrush, &borderPen);

        DrawLauncherCheckbox(g, kRcChkDesktop, g_app.optDesktopShortcut, g_app.hoverId == 10, L"Создать ярлык на Рабочем столе", bodyFont);
        DrawLauncherCheckbox(g, kRcChkStartMenu, g_app.optStartMenuShortcut, g_app.hoverId == 11, L"Добавить ярлык в меню «Пуск»", bodyFont);
        DrawLauncherCheckbox(g, kRcChkLaunch, g_app.optLaunchAfter, g_app.hoverId == 12, L"Запустить Gruppas RP Launcher после установки", bodyFont);

        g.DrawString(L"Отдельная установка Java не требуется — всё встроено в загрузчик версий.", -1, &smallFont, Gdiplus::RectF(28, kWinH - 60, 440, 24), &sfVC, &subBrush);

        // Primary Install button
        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top), static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 4 ? accentVivid : accentCol);
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        g.DrawString(L"Установить", -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);
    } else if (g_app.page == PageState::Installing || g_app.page == PageState::Uninstalling) {
        Gdiplus::RectF progCard(24, 186, kWinW - 48, 170);
        DrawRoundRect(g, progCard, 14.0f, &cardBrush, &borderPen);

        g.DrawString(g_app.page == PageState::Installing ? L"Идёт установка Gruppas RP Launcher..." : L"Идёт удаление программы...",
                     -1, &h1Font, Gdiplus::RectF(44, 206, 500, 30), &sfVC, &whiteBrush);
        g.DrawString(g_app.statusText.c_str(), -1, &bodyFont, Gdiplus::RectF(44, 244, 520, 22), &sfVC, &subBrush);

        wchar_t pctBuf[32];
        wsprintfW(pctBuf, L"%d%%", g_app.progressPercent);
        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        sfRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(pctBuf, -1, &titleFont, Gdiplus::RectF(kWinW - 140, 242, 92, 26), &sfRight, &accentLightBrush);

        // Progress Track
        Gdiplus::RectF trackRc(44, 282, kWinW - 88, 14);
        Gdiplus::SolidBrush trackBg(inputCol);
        DrawRoundRect(g, trackRc, 7.0f, &trackBg);
        if (g_app.progressPercent > 0) {
            float fillW = (kWinW - 88) * (g_app.progressPercent / 100.0f);
            if (fillW < 14.0f) fillW = 14.0f;
            Gdiplus::RectF fillRc(44, 282, fillW, 14);
            Gdiplus::LinearGradientBrush progGrad(Gdiplus::PointF(44, 282), Gdiplus::PointF(44 + fillW, 282), accentVivid, accentLight);
            DrawRoundRect(g, fillRc, 7.0f, &progGrad);
        }
    } else if (g_app.page == PageState::Done || g_app.page == PageState::Uninstalled) {
        Gdiplus::RectF doneCard(24, 186, kWinW - 48, 190);
        DrawRoundRect(g, doneCard, 14.0f, &cardBrush, &borderPen);

        Gdiplus::SolidBrush okCircle(Gdiplus::Color(255, 46, 213, 115));
        g.FillEllipse(&okCircle, 46, 214, 48, 48);
        g.DrawString(L"✓", -1, &h1Font, Gdiplus::RectF(46, 214, 48, 48), &sfCenter, &whiteBrush);

        const wchar_t *doneTitle = (g_app.page == PageState::Done) ? L"Установка успешно завершена!" : L"Удаление завершено";
        std::wstring doneMsg = (g_app.page == PageState::Done)
            ? (L"Gruppas RP Launcher 1.3.0 готов к работе.\nПапка: " + g_app.installDir)
            : L"Gruppas RP Launcher был удалён с этого компьютера.";

        g.DrawString(doneTitle, -1, &h1Font, Gdiplus::RectF(110, 214, 560, 28), &sfVC, &whiteBrush);
        g.DrawString(doneMsg.c_str(), -1, &bodyFont, Gdiplus::RectF(110, 250, 560, 50), nullptr, &subBrush);

        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top), static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 5 ? accentVivid : accentCol);
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        g.DrawString(g_app.page == PageState::Done ? L"Запустить лаунчер" : L"Готово", -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);

        if (g_app.page == PageState::Done) {
            Gdiplus::RectF sRc(static_cast<float>(kRcSecondaryBtn.left), static_cast<float>(kRcSecondaryBtn.top), static_cast<float>(kRcSecondaryBtn.right - kRcSecondaryBtn.left), static_cast<float>(kRcSecondaryBtn.bottom - kRcSecondaryBtn.top));
            Gdiplus::SolidBrush sBg(g_app.hoverId == 6 ? Gdiplus::Color(255, 42, 49, 62) : inputCol);
            DrawRoundRect(g, sRc, 10.0f, &sBg, &borderPen);
            g.DrawString(L"Закрыть", -1, &bodyFont, sRc, &sfCenter, &whiteBrush);
        }
    } else if (g_app.page == PageState::UninstallConfirm) {
        Gdiplus::RectF uCard(24, 174, kWinW - 48, 224);
        DrawRoundRect(g, uCard, 14.0f, &cardBrush, &borderPen);
        g.DrawString(L"Мастер удаления Gruppas RP Launcher", -1, &h1Font, Gdiplus::RectF(44, 188, 560, 28), &sfVC, &whiteBrush);
        std::wstring msg = L"Папка: " + g_app.uninstallTargetDir + L"\nБудут удалены программа, updater.exe, ярлыки и запись в системе:";
        g.DrawString(msg.c_str(), -1, &smallFont, Gdiplus::RectF(44, 224, kWinW - 88, 66), nullptr, &subBrush);

        DrawLauncherCheckbox(g, kRcChkUninstComp, g_app.optUninstComponents, g_app.hoverId == 20,
                             L"Удалить встроенные компоненты (.gruppaslauncher: Java, клиенты, библиотеки)", bodyFont);
        DrawLauncherCheckbox(g, kRcChkUninstInst, g_app.optUninstInstances, g_app.hoverId == 21,
                             L"Удалить пользовательские сборки, миры и настройки (instances)", bodyFont);

        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top), static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 4 ? Gdiplus::Color(255, 255, 85, 100) : Gdiplus::Color(255, 220, 53, 69));
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        g.DrawString(L"Удалить", -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);

        Gdiplus::RectF sRc(static_cast<float>(kRcSecondaryBtn.left), static_cast<float>(kRcSecondaryBtn.top), static_cast<float>(kRcSecondaryBtn.right - kRcSecondaryBtn.left), static_cast<float>(kRcSecondaryBtn.bottom - kRcSecondaryBtn.top));
        Gdiplus::SolidBrush sBg(g_app.hoverId == 6 ? Gdiplus::Color(255, 42, 49, 62) : inputCol);
        DrawRoundRect(g, sRc, 10.0f, &sBg, &borderPen);
        g.DrawString(L"Отмена", -1, &bodyFont, sRc, &sfCenter, &whiteBrush);
    } else if (g_app.page == PageState::Error) {
        Gdiplus::RectF errCard(24, 186, kWinW - 48, 190);
        DrawRoundRect(g, errCard, 14.0f, &cardBrush, &borderPen);
        Gdiplus::SolidBrush errCircle(Gdiplus::Color(255, 255, 71, 87));
        g.FillEllipse(&errCircle, 46, 214, 48, 48);
        g.DrawString(L"!", -1, &h1Font, Gdiplus::RectF(46, 214, 48, 48), &sfCenter, &whiteBrush);
        g.DrawString(L"Ошибка установки", -1, &h1Font, Gdiplus::RectF(110, 214, 540, 28), &sfVC, &whiteBrush);
        g.DrawString(g_app.errorText.c_str(), -1, &bodyFont, Gdiplus::RectF(110, 250, 560, 100), nullptr, &subBrush);

        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top), static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 5 ? accentVivid : accentCol);
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        g.DrawString(L"Закрыть", -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);
    }

    // Outer 1px border around entire window
    g.DrawRectangle(&borderPen, 0, 0, kWinW - 1, kWinH - 1);
}

int HitTestCustom(POINT pt) {
    if (PtInRect(&kRcCloseBtn, pt)) return 1;
    if (PtInRect(&kRcMinBtn, pt)) return 2;
    if (g_app.page == PageState::Ready) {
        if (PtInRect(&kRcBrowseBtn, pt)) return 3;
        if (PtInRect(&kRcPrimaryBtn, pt)) return 4;
        if (PtInRect(&kRcChkDesktop, pt)) return 10;
        if (PtInRect(&kRcChkStartMenu, pt)) return 11;
        if (PtInRect(&kRcChkLaunch, pt)) return 12;
    } else if (g_app.page == PageState::Done) {
        if (PtInRect(&kRcPrimaryBtn, pt)) return 5;
        if (PtInRect(&kRcSecondaryBtn, pt)) return 6;
    } else if (g_app.page == PageState::Uninstalled || g_app.page == PageState::Error) {
        if (PtInRect(&kRcPrimaryBtn, pt)) return 5;
    } else if (g_app.page == PageState::UninstallConfirm) {
        if (PtInRect(&kRcPrimaryBtn, pt)) return 4;
        if (PtInRect(&kRcSecondaryBtn, pt)) return 6;
        if (PtInRect(&kRcChkUninstComp, pt)) return 20;
        if (PtInRect(&kRcChkUninstInst, pt)) return 21;
    }
    return 0;
}

void BrowseForInstallFolder() {
    IFileOpenDialog *pfd = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, reinterpret_cast<void **>(&pfd))) && pfd) {
        DWORD opts = 0;
        pfd->GetOptions(&opts);
        pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST);
        pfd->SetTitle(L"Выберите папку установки Gruppas RP Launcher");
        if (SUCCEEDED(pfd->Show(g_app.hwnd))) {
            IShellItem *psi = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psi)) && psi) {
                wchar_t *path = nullptr;
                if (SUCCEEDED(psi->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    std::wstring chosen = path;
                    CoTaskMemFree(path);
                    if (!chosen.empty() && chosen.back() != L'\\') chosen += L'\\';
                    if (chosen.find(L"GruppasLauncher") == std::wstring::npos) {
                        chosen += L"GruppasLauncher";
                    } else if (chosen.back() == L'\\') {
                        chosen.pop_back();
                    }
                    g_app.installDir = chosen;
                    SetWindowTextW(g_app.editPath, g_app.installDir.c_str());
                }
                psi->Release();
            }
        }
        pfd->Release();
    }
}

void LaunchInstalledApp() {
    std::wstring exe = g_app.installDir;
    if (!exe.empty() && exe.back() != L'\\') exe += L'\\';
    exe += L"appGruppasLauncher.exe";
    ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, g_app.installDir.c_str(), SW_SHOWNORMAL);
}

void ScheduleSelfDeleteAndQuit() {
    wchar_t selfPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    wchar_t tmpDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring cmd = L"/c ping 127.0.0.1 -n 3 > nul & del /f /q \"";
    cmd += selfPath;
    cmd += L"\" & rmdir /s /q \"";
    cmd += g_app.uninstallTargetDir;
    cmd += L"\"";
    ShellExecuteW(nullptr, L"open", L"cmd.exe", cmd.c_str(), tmpDir, SW_HIDE);
    PostQuitMessage(0);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_app.editBrush = CreateSolidBrush(RGB(33, 38, 49));
        g_app.editFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_app.editPath = CreateWindowExW(0, L"EDIT", g_app.installDir.c_str(),
                                         WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                         48, 214, kWinW - 210, 20, hwnd, reinterpret_cast<HMENU>(kEditPathId),
                                         GetModuleHandleW(nullptr), nullptr);
        SendMessageW(g_app.editPath, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.editFont), TRUE);
        if (g_app.uninstallMode) {
            ShowWindow(g_app.editPath, SW_HIDE);
        }
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC hdcEdit = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdcEdit, RGB(255, 255, 255));
        SetBkColor(hdcEdit, RGB(33, 38, 49));
        return reinterpret_cast<LRESULT>(g_app.editBrush);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        HDC memDc = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, kWinW, kWinH);
        HGDIOBJ oldBmp = SelectObject(memDc, bmp);
        RenderUI(memDc);
        BitBlt(hdc, 0, 0, kWinW, kWinH, memDc, 0, 0, SRCCOPY);
        SelectObject(memDc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(memDc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        int hit = HitTestCustom(pt);
        if (hit != g_app.hoverId) {
            g_app.hoverId = hit;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&tme);
        SetCursor(LoadCursorW(nullptr, hit != 0 ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE: {
        if (g_app.hoverId != 0) {
            g_app.hoverId = 0;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        int hit = HitTestCustom(pt);
        if (hit == 1) {
            if (!g_app.workerRunning.load()) {
                if (g_app.page == PageState::Uninstalled) ScheduleSelfDeleteAndQuit();
                else PostQuitMessage(0);
            }
            return 0;
        }
        if (hit == 2) {
            ShowWindow(hwnd, SW_MINIMIZE);
            return 0;
        }
        if (hit == 0 && pt.y <= kHeaderH) {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        }
        if (g_app.page == PageState::Ready) {
            if (hit == 3) {
                BrowseForInstallFolder();
            } else if (hit == 10) {
                g_app.optDesktopShortcut = !g_app.optDesktopShortcut;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (hit == 11) {
                g_app.optStartMenuShortcut = !g_app.optStartMenuShortcut;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (hit == 12) {
                g_app.optLaunchAfter = !g_app.optLaunchAfter;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (hit == 4) {
                wchar_t buf[MAX_PATH] = {};
                GetWindowTextW(g_app.editPath, buf, MAX_PATH);
                std::wstring chosen = buf;
                while (!chosen.empty() && (chosen.back() == L' ' || chosen.back() == L'\t')) chosen.pop_back();
                if (chosen.empty()) chosen = GetDefaultInstallDir();
                g_app.installDir = chosen;
                g_app.page = PageState::Installing;
                g_app.progressPercent = 0;
                g_app.statusText = L"Подготовка...";
                ShowWindow(g_app.editPath, SW_HIDE);
                g_app.workerRunning = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                std::thread(RunInstallWorker, g_app.installDir, g_app.optDesktopShortcut, g_app.optStartMenuShortcut).detach();
            }
        } else if (g_app.page == PageState::Done) {
            if (hit == 5) {
                LaunchInstalledApp();
                PostQuitMessage(0);
            } else if (hit == 6) {
                PostQuitMessage(0);
            }
        } else if (g_app.page == PageState::Error) {
            if (hit == 5) PostQuitMessage(0);
        } else if (g_app.page == PageState::UninstallConfirm) {
            if (hit == 20) {
                g_app.optUninstComponents = !g_app.optUninstComponents;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (hit == 21) {
                g_app.optUninstInstances = !g_app.optUninstInstances;
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (hit == 4) {
                g_app.page = PageState::Uninstalling;
                g_app.progressPercent = 0;
                g_app.workerRunning = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                std::thread(RunUninstallWorker, g_app.uninstallTargetDir, g_app.optUninstComponents, g_app.optUninstInstances).detach();
            } else if (hit == 6) {
                PostQuitMessage(0);
            }
        } else if (g_app.page == PageState::Uninstalled) {
            if (hit == 5) {
                ScheduleSelfDeleteAndQuit();
            }
        }
        return 0;
    }
    case WM_APP_PROGRESS: {
        auto *p = reinterpret_cast<ProgressPayload *>(lParam);
        if (p) {
            g_app.progressPercent = p->percent;
            g_app.statusText = p->status;
            delete p;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_APP_DONE: {
        g_app.workerRunning = false;
        auto *err = reinterpret_cast<std::wstring *>(lParam);
        if (wParam != 0) {
            if (g_app.uninstallMode) {
                g_app.page = PageState::Uninstalled;
            } else {
                g_app.page = PageState::Done;
                if (g_app.optLaunchAfter) {
                    LaunchInstalledApp();
                    if (err) delete err;
                    PostQuitMessage(0);
                    return 0;
                }
            }
        } else {
            g_app.page = PageState::Error;
            g_app.errorText = err ? *err : L"Неизвестная ошибка";
        }
        if (err) delete err;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DESTROY:
        if (g_app.editBrush) DeleteObject(g_app.editBrush);
        if (g_app.editFont) DeleteObject(g_app.editFont);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int nCmdShow) {
    if (lpCmdLine && wcsncmp(lpCmdLine, L"--test-extract ", 15) == 0) {
        std::wstring target = lpCmdLine + 15;
        while (!target.empty() && (target.back() == L' ' || target.back() == L'\t')) target.pop_back();
        if (target.size() >= 2 && target.front() == L'"' && target.back() == L'"') {
            target = target.substr(1, target.size() - 2);
        }
        std::wstring err;
        bool ok = ExtractEmbeddedZip(target, err);
        if (!ok) {
            std::wstring errPath = target + L"_err.txt";
            HANDLE hf = CreateFileW(errPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) {
                int u8len = WideCharToMultiByte(CP_UTF8, 0, err.c_str(), -1, nullptr, 0, nullptr, nullptr);
                std::string u8(u8len > 0 ? u8len - 1 : 0, '\0');
                if (u8len > 1) WideCharToMultiByte(CP_UTF8, 0, err.c_str(), -1, &u8[0], u8len, nullptr, nullptr);
                DWORD w = 0;
                WriteFile(hf, u8.data(), static_cast<DWORD>(u8.size()), &w, nullptr);
                CloseHandle(hf);
            }
        }
        return ok ? 0 : 2;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken = 0;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr);

    wchar_t selfPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::wstring sp = selfPath;
    size_t sl = sp.find_last_of(L"\\/");
    std::wstring exeName = (sl != std::wstring::npos) ? sp.substr(sl + 1) : sp;
    bool isUninstallExe = (_wcsicmp(exeName.c_str(), L"Uninstall.exe") == 0);
    if ((lpCmdLine && wcsstr(lpCmdLine, L"--uninstall") != nullptr) || isUninstallExe) {
        g_app.uninstallMode = true;
        g_app.page = PageState::UninstallConfirm;
        g_app.uninstallTargetDir = (sl != std::wstring::npos) ? sp.substr(0, sl) : L"";
        // If installed in protected folder (e.g. Program Files) without admin token, elevate cleanly
        if (!g_app.uninstallTargetDir.empty() && (!lpCmdLine || wcsstr(lpCmdLine, L"--elevated") == nullptr)) {
            std::wstring probe = g_app.uninstallTargetDir + L"\\.uninst_probe.tmp";
            HANDLE hProbe = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            if (hProbe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED) {
                wchar_t tmpDir[MAX_PATH] = {};
                GetTempPathW(MAX_PATH, tmpDir);
                HINSTANCE el = ShellExecuteW(nullptr, L"runas", selfPath, L"--uninstall --elevated", tmpDir, SW_SHOWNORMAL);
                if (reinterpret_cast<INT_PTR>(el) > 32) {
                    CoUninitialize();
                    return 0;
                }
            } else if (hProbe != INVALID_HANDLE_VALUE) {
                CloseHandle(hProbe);
            }
        }
    }
    g_app.installDir = GetDefaultInstallDir();

    g_app.appIconLarge = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    g_app.appIconSmall = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 24, 24, LR_DEFAULTCOLOR));
    if (!g_app.appIconLarge) g_app.appIconLarge = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    if (!g_app.appIconSmall) g_app.appIconSmall = g_app.appIconLarge;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"GruppasInstallerWndClass";
    wc.hIcon = g_app.appIconLarge;
    wc.hIconSm = g_app.appIconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    int sx = (GetSystemMetrics(SM_CXSCREEN) - kWinW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - kWinH) / 2;
    const wchar_t *winTitle = g_app.uninstallMode ? L"Удаление Gruppas RP Launcher 1.3.0" : L"Установка Gruppas RP Launcher 1.3.0";
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, winTitle,
                                WS_POPUP | WS_CLIPCHILDREN, sx, sy, kWinW, kWinH,
                                nullptr, nullptr, hInst, nullptr);
    g_app.hwnd = hwnd;

    // Rounded corners on Windows 11 (DWMWCP_ROUND = 2)
    DWORD cornerPref = 2;
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref, sizeof(cornerPref));

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Gdiplus::GdiplusShutdown(gdiplusToken);
    CoUninitialize();
    return 0;
}
