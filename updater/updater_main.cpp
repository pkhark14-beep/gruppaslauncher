#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <gdiplus.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kWinW = 740;
constexpr int kWinH = 510;
constexpr int kHeaderH = 48;

constexpr UINT WM_UPD_PROGRESS = WM_APP + 10;
constexpr UINT WM_UPD_CHECKED  = WM_APP + 11;
constexpr UINT WM_UPD_DONE     = WM_APP + 12;

enum class Mode {
    Standalone,
    Apply
};

enum class PageState {
    Checking,
    UpToDate,
    UpdateReady,
    Applying,
    Done,
    Error
};

struct ManifestFileEntry {
    std::string path;
    uint64_t size = 0;
    std::string sha256;
};

struct RemoteReleaseInfo {
    bool valid = false;
    bool isHotfix = false;
    bool hasUpdate = false;
    std::wstring tag;
    std::wstring version;
    std::wstring localVersion = L"1.3.0";
    std::wstring zipName;
    std::wstring zipUrl;
    std::wstring zipUpdatedAt;
    std::wstring zipDigest;
    std::wstring manifestUrl;
    uint64_t zipAssetId = 0;
    uint64_t zipSize = 0;
    std::vector<std::wstring> changedFiles;
    std::wstring summaryText;
    std::wstring errorText;
};

struct ProgressMsg {
    int percent;
    std::wstring status;
    std::vector<std::wstring> files;
};

struct UpdaterState {
    HWND hwnd = nullptr;
    HICON appIconLarge = nullptr;
    HICON appIconSmall = nullptr;

    Mode mode = Mode::Standalone;
    PageState page = PageState::Checking;

    DWORD targetPid = 0;
    std::wstring targetDir;
    std::wstring zipPath;
    std::wstring metaTempPath;
    std::wstring targetVersion = L"1.3.0";
    std::wstring localVersion = L"1.3.0";
    bool isHotfix = false;
    bool relaunchAfter = false;
    bool closeRequested = false;

    int progressPercent = 0;
    std::wstring headline = L"Пожалуйста, подождите...";
    std::wstring statusText = L"Подготовка к обновлению...";
    std::wstring errorText;
    std::vector<std::wstring> changedFiles;
    RemoteReleaseInfo remote;

    int hoverId = 0; // 1=close, 2=min, 3=primary, 4=secondary
    std::atomic<bool> workerBusy{false};
};

UpdaterState g_app;

const RECT kRcCloseBtn     = {kWinW - 44, 10, kWinW - 12, 38};
const RECT kRcMinBtn       = {kWinW - 80, 10, kWinW - 48, 38};
const RECT kRcPrimaryBtn   = {kWinW - 246, kWinH - 66, kWinW - 28, kWinH - 22};
const RECT kRcSecondaryBtn = {kWinW - 422, kWinH - 66, kWinW - 258, kWinH - 22};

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

std::string WideToUtf8(const std::wstring &w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t &c : s) c = towlower(c);
    return s;
}

std::string ToLowerA(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::wstring TrimBackslashes(std::wstring p) {
    while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    return p;
}

void CreateDirectoryRecursive(const std::wstring &dir) {
    if (!dir.empty()) SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
}

bool FileExistsW(const std::wstring &path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool ReadWholeFile(const std::wstring &path, std::vector<uint8_t> &out) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz = {};
    if (!GetFileSizeEx(hf, &sz) || sz.QuadPart < 0 || sz.QuadPart > 1024LL * 1024LL * 1024LL) {
        CloseHandle(hf);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t off = 0;
    while (off < out.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(out.size() - off, 1U << 20));
        DWORD got = 0;
        if (!ReadFile(hf, out.data() + off, chunk, &got, nullptr) || got == 0) {
            CloseHandle(hf);
            return false;
        }
        off += got;
    }
    CloseHandle(hf);
    return true;
}

std::string Sha256HexBytes(const uint8_t *data, size_t len) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    DWORD hashLen = 0, cbData = 0;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return "";
    if (BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return "";
    }
    std::vector<uint8_t> hashBuf(hashLen);
    if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return "";
    }
    if (len > 0) {
        BCryptHashData(hHash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0);
    }
    BCryptFinishHash(hHash, hashBuf.data(), hashLen, 0);
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);

    static const char *hex = "0123456789abcdef";
    std::string out;
    out.reserve(hashBuf.size() * 2);
    for (uint8_t b : hashBuf) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0xF]);
    }
    return out;
}

std::string Sha256HexFile(const std::wstring &path) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return "";
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    DWORD hashLen = 0, cbData = 0;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        CloseHandle(hf);
        return "";
    }
    BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0);
    std::vector<uint8_t> hashBuf(hashLen);
    if (BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        CloseHandle(hf);
        return "";
    }
    std::vector<uint8_t> buf(256 * 1024);
    DWORD got = 0;
    while (ReadFile(hf, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr) && got > 0) {
        BCryptHashData(hHash, buf.data(), got, 0);
    }
    BCryptFinishHash(hHash, hashBuf.data(), hashLen, 0);
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    CloseHandle(hf);

    static const char *hex = "0123456789abcdef";
    std::string out;
    out.reserve(hashBuf.size() * 2);
    for (uint8_t b : hashBuf) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0xF]);
    }
    return out;
}

std::wstring ReadExeFileVersion(const std::wstring &exePath) {
    DWORD dummy = 0;
    DWORD sz = GetFileVersionInfoSizeW(exePath.c_str(), &dummy);
    if (sz == 0) return L"";
    std::vector<uint8_t> buf(sz);
    if (!GetFileVersionInfoW(exePath.c_str(), 0, sz, buf.data())) return L"";
    VS_FIXEDFILEINFO *ffi = nullptr;
    UINT len = 0;
    if (VerQueryValueW(buf.data(), L"\\", reinterpret_cast<void **>(&ffi), &len) && ffi && len >= sizeof(VS_FIXEDFILEINFO)) {
        wchar_t ver[64];
        wsprintfW(ver, L"%u.%u.%u",
                  static_cast<unsigned>(HIWORD(ffi->dwFileVersionMS)),
                  static_cast<unsigned>(LOWORD(ffi->dwFileVersionMS)),
                  static_cast<unsigned>(HIWORD(ffi->dwFileVersionLS)));
        return ver;
    }
    return L"";
}

int CompareSemver(const std::wstring &aRaw, const std::wstring &bRaw) {
    auto parse = [](std::wstring s) {
        if (!s.empty() && (s[0] == L'v' || s[0] == L'V')) s = s.substr(1);
        std::vector<int> parts;
        size_t pos = 0;
        while (pos < s.size()) {
            size_t dot = s.find(L'.', pos);
            std::wstring seg = (dot == std::wstring::npos) ? s.substr(pos) : s.substr(pos, dot - pos);
            int val = 0;
            for (wchar_t ch : seg) {
                if (ch >= L'0' && ch <= L'9') val = val * 10 + (ch - L'0');
                else break;
            }
            parts.push_back(val);
            if (dot == std::wstring::npos) break;
            pos = dot + 1;
        }
        return parts;
    };
    auto pa = parse(aRaw), pb = parse(bRaw);
    size_t n = std::max(pa.size(), pb.size());
    for (size_t i = 0; i < n; ++i) {
        int va = i < pa.size() ? pa[i] : 0;
        int vb = i < pb.size() ? pb[i] : 0;
        if (va != vb) return va > vb ? 1 : -1;
    }
    return 0;
}

// Minimal JSON DOM
struct JsonVal {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double num = 0.0;
    uint64_t u64 = 0;
    std::string str;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    const JsonVal *get(const std::string &k) const {
        if (type != Object) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string asStr(const std::string &def = "") const { return type == String ? str : def; }
    bool asBool(bool def = false) const { return type == Bool ? b : def; }
    uint64_t asU64(uint64_t def = 0) const { return type == Number ? u64 : def; }
};

struct JsonParser {
    const std::string &s;
    size_t p = 0;

    void skipWs() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p;
    }
    std::string parseStr() {
        if (p >= s.size() || s[p] != '"') return "";
        ++p;
        std::string out;
        while (p < s.size()) {
            char c = s[p++];
            if (c == '"') break;
            if (c == '\\' && p < s.size()) {
                char e = s[p++];
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    if (p + 4 <= s.size()) {
                        unsigned code = static_cast<unsigned>(std::strtoul(s.substr(p, 4).c_str(), nullptr, 16));
                        p += 4;
                        if (code < 0x80) out.push_back(static_cast<char>(code));
                        else if (code < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        }
                    }
                    break;
                default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }
    JsonVal parseVal() {
        skipWs();
        JsonVal v;
        if (p >= s.size()) return v;
        char c = s[p];
        if (c == '"') {
            v.type = JsonVal::String;
            v.str = parseStr();
        } else if (c == '{') {
            v.type = JsonVal::Object;
            ++p;
            skipWs();
            if (p < s.size() && s[p] == '}') { ++p; return v; }
            while (p < s.size()) {
                skipWs();
                std::string k = parseStr();
                skipWs();
                if (p < s.size() && s[p] == ':') ++p;
                v.obj[k] = parseVal();
                skipWs();
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == '}') { ++p; break; }
                break;
            }
        } else if (c == '[') {
            v.type = JsonVal::Array;
            ++p;
            skipWs();
            if (p < s.size() && s[p] == ']') { ++p; return v; }
            while (p < s.size()) {
                v.arr.push_back(parseVal());
                skipWs();
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == ']') { ++p; break; }
                break;
            }
        } else if (c == 't' && s.compare(p, 4, "true") == 0) {
            v.type = JsonVal::Bool; v.b = true; p += 4;
        } else if (c == 'f' && s.compare(p, 5, "false") == 0) {
            v.type = JsonVal::Bool; v.b = false; p += 5;
        } else if (c == 'n' && s.compare(p, 4, "null") == 0) {
            v.type = JsonVal::Null; p += 4;
        } else if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            v.type = JsonVal::Number;
            size_t start = p;
            if (s[p] == '-') ++p;
            while (p < s.size() && (std::isdigit(static_cast<unsigned char>(s[p])) || s[p] == '.' || s[p] == 'e' || s[p] == 'E' || s[p] == '+' || s[p] == '-')) ++p;
            std::string numStr = s.substr(start, p - start);
            v.num = std::strtod(numStr.c_str(), nullptr);
            v.u64 = static_cast<uint64_t>(std::strtoull(numStr.c_str(), nullptr, 10));
        }
        return v;
    }
};

JsonVal ParseJson(const std::string &txt) {
    JsonParser jp{txt, 0};
    return jp.parseVal();
}

void PostProgress(int pct, const std::wstring &status, const std::vector<std::wstring> &files = {}) {
    auto *pm = new ProgressMsg{pct, status, files};
    if (!PostMessageW(g_app.hwnd, WM_UPD_PROGRESS, 0, reinterpret_cast<LPARAM>(pm))) delete pm;
}

void PostDone(bool ok, const std::wstring &err = L"") {
    auto *p = new std::wstring(err);
    if (!PostMessageW(g_app.hwnd, WM_UPD_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(p))) delete p;
}

bool HttpGetBytes(const std::wstring &url, std::vector<uint8_t> &out, std::wstring &errOut,
                  const std::wstring &accept = L"*/*", bool withProgress = false, const std::wstring &progressLabel = L"") {
    URL_COMPONENTSW uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2047;
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc)) {
        errOut = L"Неверный URL: " + url;
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"GruppasUpdater/1.3.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) { errOut = L"WinHttpOpen failed"; return false; }

    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); errOut = L"Не удалось подключиться к серверу"; return false; }

    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); errOut = L"WinHttpOpenRequest failed"; return false; }

    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));
    WinHttpSetTimeouts(hReq, 10000, 15000, 30000, 60000);

    std::wstring hdr = L"Accept: " + accept + L"\r\n";
    WinHttpAddRequestHeaders(hReq, hdr.c_str(), static_cast<DWORD>(hdr.size()), WINHTTP_ADDREQ_FLAG_ADD);

    BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(hReq, nullptr);
    DWORD statusCode = 0, stSz = sizeof(statusCode);
    if (ok) WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &stSz, WINHTTP_NO_HEADER_INDEX);
    if (!ok || statusCode < 200 || statusCode >= 300) {
        errOut = L"HTTP ошибка " + std::to_wstring(statusCode);
        WinHttpCloseHandle(hReq); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD contentLen = 0, clSz = sizeof(contentLen);
    WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &contentLen, &clSz, WINHTTP_NO_HEADER_INDEX);

    out.clear();
    if (contentLen > 0) out.reserve(contentLen);

    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        std::vector<uint8_t> chunk(avail);
        DWORD read = 0;
        if (WinHttpReadData(hReq, chunk.data(), avail, &read) && read > 0) {
            out.insert(out.end(), chunk.begin(), chunk.begin() + read);
            if (withProgress && contentLen > 0) {
                int pct = static_cast<int>(std::min<uint64_t>(95, (out.size() * 95ULL) / contentLen));
                PostProgress(pct, progressLabel + L" (" + std::to_wstring(out.size() / (1024 * 1024)) + L" МБ)");
            }
        }
    }

    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return true;
}

// ZIP Reader
struct ZipEntry {
    std::wstring relPath;
    uint16_t method;
    uint32_t crc32;
    uint32_t compSize;
    uint32_t uncompSize;
    uint32_t localOffset;
    bool isDir;
};

uint16_t ReadU16(const uint8_t *p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}
uint32_t ReadU32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool ParseZipEntries(const uint8_t *data, size_t size, std::vector<ZipEntry> &entries, std::wstring &errOut) {
    if (!data || size < 22) { errOut = L"Архив пуст или повреждён."; return false; }
    int64_t eocdOffset = -1;
    int64_t minSearch = (size > 65557) ? static_cast<int64_t>(size) - 65557 : 0;
    for (int64_t i = static_cast<int64_t>(size) - 22; i >= minSearch; --i) {
        if (ReadU32(data + i) == 0x06054b50u) { eocdOffset = i; break; }
    }
    if (eocdOffset < 0) { errOut = L"Не найдено оглавление ZIP-архива."; return false; }

    uint16_t entryCount = ReadU16(data + eocdOffset + 10);
    uint32_t cdOffset = ReadU32(data + eocdOffset + 16);
    if (cdOffset >= size) { errOut = L"Повреждено смещение ZIP-архива."; return false; }

    entries.clear();
    entries.reserve(entryCount);
    size_t pos = cdOffset;
    for (uint16_t i = 0; i < entryCount; ++i) {
        if (pos + 46 > size || ReadU32(data + pos) != 0x02014b50u) {
            errOut = L"Повреждена запись ZIP-архива.";
            return false;
        }
        uint16_t method = ReadU16(data + pos + 10);
        uint32_t crc = ReadU32(data + pos + 16);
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
        for (wchar_t &ch : wRel) if (ch == L'/') ch = L'\\';
        if (wRel.find(L"..") != std::wstring::npos || (!wRel.empty() && wRel[0] == L'\\')) continue;
        entries.push_back({wRel, method, crc, compSize, uncompSize, localOffset, isDir});
    }

    // Smart top-level folder strip if zip wraps files in a single subfolder containing appGruppasLauncher.exe
    std::wstring commonRoot;
    bool allSameRoot = !entries.empty();
    bool nestedExeFound = false;
    for (const auto &e : entries) {
        size_t sl = e.relPath.find(L'\\');
        if (sl == std::wstring::npos) { allSameRoot = false; break; }
        std::wstring r = e.relPath.substr(0, sl + 1);
        if (commonRoot.empty()) commonRoot = r;
        else if (commonRoot != r) { allSameRoot = false; break; }
        if (ToLowerW(e.relPath.substr(sl + 1)) == L"appgruppaslauncher.exe") nestedExeFound = true;
    }
    if (allSameRoot && nestedExeFound && !commonRoot.empty()) {
        for (auto &e : entries) {
            if (e.relPath.size() > commonRoot.size()) e.relPath = e.relPath.substr(commonRoot.size());
            else e.relPath.clear();
        }
        entries.erase(std::remove_if(entries.begin(), entries.end(), [](const ZipEntry &e) { return e.relPath.empty(); }), entries.end());
    }
    return true;
}

bool InflateZipEntry(const uint8_t *data, size_t size, const ZipEntry &e, std::vector<uint8_t> &outBuf, std::wstring &errOut) {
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
        if (e.compSize != e.uncompSize) { errOut = L"Размер не совпадает: " + e.relPath; return false; }
        if (e.uncompSize > 0) std::memcpy(outBuf.data(), srcPtr, e.uncompSize);
        return true;
    }
    if (e.method == 8) {
        z_stream zs = {};
        zs.next_in = const_cast<Bytef *>(srcPtr);
        zs.avail_in = e.compSize;
        zs.next_out = outBuf.empty() ? nullptr : outBuf.data();
        zs.avail_out = e.uncompSize;
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) { errOut = L"Ошибка inflateInit2: " + e.relPath; return false; }
        int zret = e.uncompSize > 0 ? inflate(&zs, Z_FINISH) : Z_STREAM_END;
        inflateEnd(&zs);
        if (zret != Z_STREAM_END && zret != Z_OK) { errOut = L"Ошибка распаковки: " + e.relPath; return false; }
        return true;
    }
    errOut = L"Неподдерживаемый метод сжатия: " + e.relPath;
    return false;
}

void WaitAndKillLauncher(DWORD pidHint, const std::wstring &targetDir) {
    if (pidHint != 0) {
        HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pidHint);
        if (h) {
            if (WaitForSingleObject(h, 4500) == WAIT_TIMEOUT) {
                TerminateProcess(h, 0);
                WaitForSingleObject(h, 2000);
            }
            CloseHandle(h);
        }
    }
    std::wstring cleanTarget = ToLowerW(TrimBackslashes(targetDir));
    for (int attempt = 0; attempt < 2; ++attempt) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) break;
        PROCESSENTRY32W pe = {};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, L"appGruppasLauncher.exe") == 0) {
                    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                    if (hp) {
                        wchar_t exeBuf[MAX_PATH] = {};
                        DWORD bLen = MAX_PATH;
                        bool match = true;
                        if (!cleanTarget.empty() && QueryFullProcessImageNameW(hp, 0, exeBuf, &bLen)) {
                            std::wstring procPath = ToLowerW(exeBuf);
                            match = procPath.rfind(cleanTarget, 0) == 0;
                        }
                        if (match) {
                            if (attempt == 0) WaitForSingleObject(hp, 1500);
                            else { TerminateProcess(hp, 0); WaitForSingleObject(hp, 2000); }
                        }
                        CloseHandle(hp);
                    }
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
}

bool WriteFileAtomicWithRetry(const std::wstring &destPath, const std::vector<uint8_t> &bytes, std::wstring &errOut) {
    std::wstring tmpPath = destPath + L".tmp_upd";
    for (int retry = 0; retry < 8; ++retry) {
        HANDLE hf = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            BOOL ok = bytes.empty() ? TRUE : WriteFile(hf, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
            CloseHandle(hf);
            if (ok && written == bytes.size()) {
                if (MoveFileExW(tmpPath.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                    return true;
                }
            }
            DeleteFileW(tmpPath.c_str());
        }
        Sleep(250);
    }
    errOut = L"Не удалось заменить файл (возможно, занят процессом): " + destPath;
    return false;
}

void RunApplyWorker() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    PostProgress(4, L"Ожидание завершения работы Gruppas RP Launcher...");
    WaitAndKillLauncher(g_app.targetPid, g_app.targetDir);

    PostProgress(10, L"Чтение архива обновления...");
    std::vector<uint8_t> zipBytes;
    if (!ReadWholeFile(g_app.zipPath, zipBytes)) {
        CoUninitialize();
        PostDone(false, L"Не удалось прочитать файл обновления: " + g_app.zipPath);
        return;
    }

    std::vector<ZipEntry> entries;
    std::wstring err;
    if (!ParseZipEntries(zipBytes.data(), zipBytes.size(), entries, err)) {
        CoUninitialize();
        PostDone(false, err);
        return;
    }

    std::wstring cleanTarget = TrimBackslashes(g_app.targetDir);
    CreateDirectoryRecursive(cleanTarget);

    PostProgress(16, L"Сверка файлов и определение изменений...");
    std::vector<std::wstring> replacedFiles;
    std::vector<uint8_t> buf;
    const size_t total = entries.size();
    for (size_t i = 0; i < total; ++i) {
        if (g_app.closeRequested) break;
        const ZipEntry &e = entries[i];
        std::wstring destFull = cleanTarget + L"\\" + e.relPath;
        if (e.isDir) {
            CreateDirectoryRecursive(destFull);
            continue;
        }
        size_t ls = destFull.find_last_of(L'\\');
        if (ls != std::wstring::npos) CreateDirectoryRecursive(destFull.substr(0, ls));

        if (!InflateZipEntry(zipBytes.data(), zipBytes.size(), e, buf, err)) {
            CoUninitialize();
            PostDone(false, err);
            return;
        }

        // Check if file actually changed (by size & SHA-256)
        bool changed = true;
        if (FileExistsW(destFull)) {
            std::string oldHash = Sha256HexFile(destFull);
            std::string newHash = Sha256HexBytes(buf.data(), buf.size());
            if (!oldHash.empty() && oldHash == newHash) changed = false;
        }

        if (changed) {
            if (!WriteFileAtomicWithRetry(destFull, buf, err)) {
                CoUninitialize();
                PostDone(false, err);
                return;
            }
            std::wstring relDisplay = e.relPath;
            for (wchar_t &c : relDisplay) if (c == L'\\') c = L'/';
            replacedFiles.push_back(relDisplay);
        }

        if (i % 2 == 0 || i + 1 == total) {
            int pct = 18 + static_cast<int>(((i + 1) * 74) / (total > 0 ? total : 1));
            std::wstring shortName = e.relPath;
            size_t s = shortName.find_last_of(L'\\');
            if (s != std::wstring::npos) shortName = shortName.substr(s + 1);
            PostProgress(pct, (changed ? L"Замена: " : L"Проверка: ") + shortName, replacedFiles);
        }
    }

    if (!g_app.metaTempPath.empty() && FileExistsW(g_app.metaTempPath)) {
        PostProgress(94, L"Обновление сведений о версии...", replacedFiles);
        std::wstring metaDest = cleanTarget + L"\\.launcher_meta.json";
        CopyFileW(g_app.metaTempPath.c_str(), metaDest.c_str(), FALSE);
        DeleteFileW(g_app.metaTempPath.c_str());
    }

    // Update DisplayVersion in Windows Uninstall registry key if present
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\GruppasLauncher",
                      0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"DisplayVersion", 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(g_app.targetVersion.c_str()),
                       static_cast<DWORD>((g_app.targetVersion.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
    }

    // Clean temporary zip
    if (!g_app.zipPath.empty()) {
        DeleteFileW(g_app.zipPath.c_str());
    }

    if (replacedFiles.empty()) replacedFiles.push_back(L"Все файлы уже совпадают с пакетом обновления");
    PostProgress(100, L"Обновление успешно завершено!", replacedFiles);
    Sleep(700);
    CoUninitialize();
    PostDone(true);
}

RemoteReleaseInfo FetchRemoteState() {
    RemoteReleaseInfo info;
    std::wstring exePath = TrimBackslashes(g_app.targetDir) + L"\\appGruppasLauncher.exe";
    std::wstring fv = ReadExeFileVersion(exePath);
    if (!fv.empty()) info.localVersion = fv;

    std::vector<uint8_t> relBytes;
    std::wstring err;
    if (!HttpGetBytes(L"https://api.github.com/repos/pkhark14-beep/gruppaslauncher/releases", relBytes, err, L"application/vnd.github+json")) {
        info.errorText = L"Не удалось связаться с GitHub: " + err;
        return info;
    }

    JsonVal releases = ParseJson(std::string(relBytes.begin(), relBytes.end()));
    if (releases.type != JsonVal::Array || releases.arr.empty()) {
        info.errorText = L"На GitHub не найдены опубликованные релизы.";
        return info;
    }

    const JsonVal *bestRel = nullptr;
    std::wstring bestTag, bestClean;
    for (const JsonVal &rel : releases.arr) {
        if (rel.type != JsonVal::Object) continue;
        const JsonVal *draft = rel.get("draft");
        if (draft && draft->asBool(false)) continue;
        const JsonVal *tagV = rel.get("tag_name");
        if (!tagV || tagV->asStr().empty()) continue;
        std::wstring tag = Utf8ToWide(tagV->asStr());
        std::wstring clean = (!tag.empty() && (tag[0] == L'v' || tag[0] == L'V')) ? tag.substr(1) : tag;
        if (!bestRel || CompareSemver(clean, bestClean) > 0) {
            bestRel = &rel;
            bestTag = tag;
            bestClean = clean;
        }
    }

    if (!bestRel) {
        info.errorText = L"Нет доступных релизов в репозитории.";
        return info;
    }

    info.valid = true;
    info.tag = bestTag;
    info.version = bestClean;

    const JsonVal *assets = bestRel->get("assets");
    if (assets && assets->type == JsonVal::Array) {
        for (const JsonVal &a : assets->arr) {
            std::wstring name = Utf8ToWide(a.get("name") ? a.get("name")->asStr() : "");
            std::wstring dlUrl = Utf8ToWide(a.get("browser_download_url") ? a.get("browser_download_url")->asStr() : "");
            std::wstring upd = Utf8ToWide(a.get("updated_at") ? a.get("updated_at")->asStr() : "");
            std::wstring dig = Utf8ToWide(a.get("digest") ? a.get("digest")->asStr() : "");
            uint64_t aid = a.get("id") ? a.get("id")->asU64() : 0;
            uint64_t asz = a.get("size") ? a.get("size")->asU64() : 0;
            std::wstring lowName = ToLowerW(name);
            if (lowName == L"launcher-manifest.json") {
                info.manifestUrl = dlUrl;
            } else if (lowName.size() > 4 && lowName.substr(lowName.size() - 4) == L".zip") {
                info.zipName = name;
                info.zipUrl = dlUrl;
                info.zipUpdatedAt = upd;
                info.zipDigest = dig;
                info.zipAssetId = aid;
                info.zipSize = asz;
            }
        }
    }

    int verCmp = CompareSemver(info.version, info.localVersion);
    std::vector<ManifestFileEntry> manifestFiles;
    if (!info.manifestUrl.empty()) {
        std::vector<uint8_t> mBytes;
        std::wstring mErr;
        if (HttpGetBytes(info.manifestUrl, mBytes, mErr, L"*/*")) {
            JsonVal mj = ParseJson(std::string(mBytes.begin(), mBytes.end()));
            const JsonVal *files = mj.get("files");
            if (files && files->type == JsonVal::Array) {
                for (const JsonVal &fe : files->arr) {
                    ManifestFileEntry mfe;
                    mfe.path = fe.get("path") ? fe.get("path")->asStr() : "";
                    mfe.size = fe.get("size") ? fe.get("size")->asU64() : 0;
                    mfe.sha256 = ToLowerA(fe.get("sha256") ? fe.get("sha256")->asStr() : "");
                    if (!mfe.path.empty()) manifestFiles.push_back(mfe);
                }
            }
        }
    }

    if (!manifestFiles.empty()) {
        std::wstring cleanTarget = TrimBackslashes(g_app.targetDir);
        for (const auto &mf : manifestFiles) {
            std::wstring wRel = Utf8ToWide(mf.path);
            std::wstring wSlash = wRel;
            for (wchar_t &ch : wRel) if (ch == L'/') ch = L'\\';
            std::wstring full = cleanTarget + L"\\" + wRel;
            if (!FileExistsW(full)) {
                info.changedFiles.push_back(wSlash + L" (отсутствует)");
            } else if (!mf.sha256.empty()) {
                std::string localSha = Sha256HexFile(full);
                if (!localSha.empty() && localSha != mf.sha256) {
                    info.changedFiles.push_back(wSlash);
                }
            }
        }
    }

    if (verCmp > 0) {
        info.hasUpdate = true;
        info.isHotfix = false;
        info.summaryText = L"Доступно обновление до версии " + info.version;
        if (info.changedFiles.empty() && !info.zipName.empty()) {
            info.changedFiles.push_back(info.zipName);
        }
    } else if (verCmp == 0) {
        if (!info.changedFiles.empty()) {
            info.hasUpdate = true;
            info.isHotfix = true;
            info.summaryText = L"Обнаружен перезалив или повреждённые файлы (v" + info.version + L")";
        } else {
            // Check .launcher_meta.json fallback if no manifest was present
            std::vector<uint8_t> metaBytes;
            if (ReadWholeFile(TrimBackslashes(g_app.targetDir) + L"\\.launcher_meta.json", metaBytes)) {
                JsonVal meta = ParseJson(std::string(metaBytes.begin(), metaBytes.end()));
                std::wstring mTag = Utf8ToWide(meta.get("tag") ? meta.get("tag")->asStr() : "");
                std::wstring mUpd = Utf8ToWide(meta.get("zipUpdatedAt") ? meta.get("zipUpdatedAt")->asStr() : "");
                std::wstring mDig = Utf8ToWide(meta.get("zipDigest") ? meta.get("zipDigest")->asStr() : "");
                uint64_t mAid = meta.get("zipAssetId") ? meta.get("zipAssetId")->asU64() : 0;
                bool differs = (mTag == info.tag) &&
                    ((!info.zipDigest.empty() && !mDig.empty() && info.zipDigest != mDig) ||
                     (info.zipAssetId > 0 && mAid > 0 && info.zipAssetId != mAid) ||
                     (!info.zipUpdatedAt.empty() && !mUpd.empty() && info.zipUpdatedAt != mUpd));
                if (differs) {
                    info.hasUpdate = true;
                    info.isHotfix = true;
                    info.changedFiles.push_back(info.zipName.empty() ? L"Пакет исправления" : info.zipName);
                    info.summaryText = L"Доступно исправление сборки на GitHub (v" + info.version + L")";
                }
            }
            if (!info.hasUpdate) {
                info.summaryText = L"Установлена актуальная версия " + info.localVersion + L", все файлы целы";
            }
        }
    } else {
        info.summaryText = L"Текущая версия " + info.localVersion + L" актуальна";
    }
    return info;
}

void RunCheckWorker() {
    RemoteReleaseInfo res = FetchRemoteState();
    auto *copy = new RemoteReleaseInfo(res);
    if (!PostMessageW(g_app.hwnd, WM_UPD_CHECKED, 0, reinterpret_cast<LPARAM>(copy))) delete copy;
}

void RunDownloadAndStageWorker() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (g_app.remote.zipUrl.empty()) {
        CoUninitialize();
        PostDone(false, L"В релизе GitHub не найден ZIP-архив обновления.");
        return;
    }

    PostProgress(5, L"Скачивание пакета обновления с GitHub...");
    std::vector<uint8_t> zipBytes;
    std::wstring err;
    if (!HttpGetBytes(g_app.remote.zipUrl, zipBytes, err, L"*/*", true, L"Загрузка обновления")) {
        CoUninitialize();
        PostDone(false, L"Ошибка скачивания обновления: " + err);
        return;
    }

    wchar_t tmpDir[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring zipOut = std::wstring(tmpDir) + L"GruppasLauncher_update.zip";
    HANDLE hf = CreateFileW(zipOut.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        CoUninitialize();
        PostDone(false, L"Не удалось сохранить архив во временную папку.");
        return;
    }
    DWORD w = 0;
    WriteFile(hf, zipBytes.data(), static_cast<DWORD>(zipBytes.size()), &w, nullptr);
    CloseHandle(hf);

    // Stage meta json
    std::wstring metaOut = std::wstring(tmpDir) + L"gruppas_new_meta.json";
    std::string metaJson = "{\n  \"version\": \"" + WideToUtf8(g_app.remote.version) + "\",\n"
        "  \"tag\": \"" + WideToUtf8(g_app.remote.tag) + "\",\n"
        "  \"zipAssetId\": " + std::to_string(g_app.remote.zipAssetId) + ",\n"
        "  \"zipUpdatedAt\": \"" + WideToUtf8(g_app.remote.zipUpdatedAt) + "\",\n"
        "  \"zipDigest\": \"" + WideToUtf8(g_app.remote.zipDigest) + "\"\n}\n";
    HANDLE hm = CreateFileW(metaOut.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hm != INVALID_HANDLE_VALUE) {
        WriteFile(hm, metaJson.data(), static_cast<DWORD>(metaJson.size()), &w, nullptr);
        CloseHandle(hm);
    }

    // Copy updater to %TEMP% so targetDir\updater.exe can also be replaced safely
    wchar_t selfPath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    std::wstring stageDir = std::wstring(tmpDir) + L"gruppas_updater_stage";
    CreateDirectoryRecursive(stageDir);
    std::wstring stageExe = stageDir + L"\\updater.exe";
    CopyFileW(selfPath, stageExe.c_str(), FALSE);

    std::wstring args = L"--apply --target \"" + g_app.targetDir + L"\" --zip \"" + zipOut +
                        L"\" --version \"" + g_app.remote.version +
                        L"\" --hotfix " + (g_app.remote.isHotfix ? L"1" : L"0") +
                        L" --meta \"" + metaOut + L"\" --relaunch";

    CoUninitialize();
    HINSTANCE res = ShellExecuteW(nullptr, L"runas", stageExe.c_str(), args.c_str(), tmpDir, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) <= 32) {
        PostDone(false, L"Не удалось запустить установку от имени администратора.");
        return;
    }
    PostQuitMessage(0);
}

void LaunchMainLauncher() {
    std::wstring exe = TrimBackslashes(g_app.targetDir) + L"\\appGruppasLauncher.exe";
    if (FileExistsW(exe)) {
        ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, g_app.targetDir.c_str(), SW_SHOWNORMAL);
    }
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
    const Gdiplus::Color amberCol(255, 243, 156, 18);     // #F39C12
    const Gdiplus::Color greenCol(255, 46, 213, 115);     // #2ED573
    const Gdiplus::Color redCol(255, 232, 65, 24);        // #E84118
    const Gdiplus::Color subTextCol(255, 140, 149, 165);

    g.Clear(bgCol);

    Gdiplus::SolidBrush panelBrush(panelCol);
    g.FillRectangle(&panelBrush, 0, 0, kWinW, kHeaderH);
    Gdiplus::Pen borderPen(borderCol, 1.0f);
    g.DrawLine(&borderPen, 0, kHeaderH, kWinW, kHeaderH);

    if (g_app.appIconSmall) {
        DrawIconEx(hdc, 16, 12, g_app.appIconSmall, 24, 24, 0, nullptr, DI_NORMAL);
    }

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font titleFont(&ff, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font h1Font(&ff, 21.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font bodyFont(&ff, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font boldBtnFont(&ff, 13.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font smallFont(&ff, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font monoFont(&ff, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 255, 255, 255));
    Gdiplus::SolidBrush subBrush(subTextCol);
    Gdiplus::SolidBrush accentLightBrush(accentLight);
    Gdiplus::SolidBrush amberBrush(amberCol);

    Gdiplus::StringFormat sfVC;
    sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::StringFormat sfCenter;
    sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    g.DrawString(L"Gruppas Updater", -1, &titleFont, Gdiplus::RectF(48, 0, 145, kHeaderH), &sfVC, &whiteBrush);

    // Admin + Version badge
    std::wstring verBadge = g_app.isHotfix ? (L"Исправление v" + g_app.targetVersion) : (L"v" + g_app.targetVersion);
    Gdiplus::RectF badgeRc(190, 13, 120, 22);
    Gdiplus::SolidBrush badgeBg(Gdiplus::Color(48, 124, 58, 237));
    Gdiplus::Pen badgeBorder(accentVivid, 1.0f);
    DrawRoundRect(g, badgeRc, 11.0f, &badgeBg, &badgeBorder);
    g.DrawString(verBadge.c_str(), -1, &smallFont, badgeRc, &sfCenter, &accentLightBrush);

    Gdiplus::RectF admRc(318, 13, 108, 22);
    Gdiplus::SolidBrush admBg(Gdiplus::Color(35, 243, 156, 18));
    Gdiplus::Pen admBorder(Gdiplus::Color(120, 243, 156, 18), 1.0f);
    DrawRoundRect(g, admRc, 11.0f, &admBg, &admBorder);
    g.DrawString(L"Администратор", -1, &smallFont, admRc, &sfCenter, &amberBrush);

    auto drawSysBtn = [&](const RECT &rc, const wchar_t *glyph, bool hovered, bool danger) {
        Gdiplus::RectF r(static_cast<float>(rc.left), static_cast<float>(rc.top),
                         static_cast<float>(rc.right - rc.left), static_cast<float>(rc.bottom - rc.top));
        Gdiplus::SolidBrush b(hovered ? (danger ? redCol : Gdiplus::Color(255, 37, 42, 52)) : Gdiplus::Color(0, 0, 0, 0));
        if (hovered) DrawRoundRect(g, r, 7.0f, &b);
        Gdiplus::SolidBrush tc(hovered ? Gdiplus::Color(255, 255, 255, 255) : subTextCol);
        g.DrawString(glyph, -1, &boldBtnFont, r, &sfCenter, &tc);
    };
    drawSysBtn(kRcMinBtn, L"—", g_app.hoverId == 2, false);
    if (!g_app.workerBusy.load() || g_app.page != PageState::Applying) {
        drawSysBtn(kRcCloseBtn, L"✕", g_app.hoverId == 1, true);
    }

    // Banner Card
    Gdiplus::SolidBrush cardBrush(cardCol);
    Gdiplus::RectF bannerRc(24, 64, kWinW - 48, 96);
    DrawRoundRect(g, bannerRc, 14.0f, &cardBrush, &borderPen);

    Gdiplus::LinearGradientBrush accentGrad(Gdiplus::PointF(24, 64), Gdiplus::PointF(24, 160), accentVivid, accentLight);
    DrawRoundRect(g, Gdiplus::RectF(24, 76, 4, 72), 2.0f, &accentGrad);

    Gdiplus::RectF iconBox(44, 82, 60, 60);
    Gdiplus::SolidBrush iconBg(Gdiplus::Color(38, 124, 58, 237));
    DrawRoundRect(g, iconBox, 14.0f, &iconBg, &badgeBorder);
    if (g_app.appIconLarge) {
        DrawIconEx(hdc, 54, 92, g_app.appIconLarge, 40, 40, 0, nullptr, DI_NORMAL);
    }

    std::wstring banTitle = L"Центр обновления Gruppas RP Launcher";
    std::wstring banSub = L"Проверка целостности файлов, установка исправлений и новых версий.";
    if (g_app.page == PageState::Applying) {
        banTitle = L"Пожалуйста, подождите...";
        banSub = L"⚠ Не закрывайте программу — идёт обновление файлов лаунчера.";
    } else if (g_app.page == PageState::Done) {
        banTitle = L"Обновление завершено!";
        banSub = L"Все изменённые файлы заменены. Можно продолжать работу.";
    } else if (g_app.page == PageState::Error) {
        banTitle = L"Ошибка обновления";
        banSub = L"Не удалось завершить операцию. Подробности указаны ниже.";
    }

    g.DrawString(banTitle.c_str(), -1, &h1Font, Gdiplus::RectF(120, 78, kWinW - 150, 30), &sfVC, &whiteBrush);
    g.DrawString(banSub.c_str(), -1, &bodyFont, Gdiplus::RectF(120, 110, kWinW - 154, 38), nullptr,
                 g_app.page == PageState::Applying ? &amberBrush : &subBrush);

    // Main Content Card
    Gdiplus::RectF mainCard(24, 174, kWinW - 48, 252);
    DrawRoundRect(g, mainCard, 14.0f, &cardBrush, &borderPen);

    if (g_app.page == PageState::Applying || g_app.page == PageState::Checking) {
        g.DrawString(g_app.statusText.c_str(), -1, &titleFont, Gdiplus::RectF(44, 192, kWinW - 170, 26), &sfVC, &whiteBrush);

        wchar_t pctBuf[32];
        wsprintfW(pctBuf, L"%d%%", g_app.progressPercent);
        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        sfRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(pctBuf, -1, &titleFont, Gdiplus::RectF(kWinW - 134, 192, 90, 26), &sfRight, &accentLightBrush);

        // Progress Track
        Gdiplus::RectF trackRc(44, 228, kWinW - 88, 12);
        Gdiplus::SolidBrush trackBg(inputCol);
        DrawRoundRect(g, trackRc, 6.0f, &trackBg);
        int showPct = (g_app.page == PageState::Checking && g_app.progressPercent == 0) ? 35 : g_app.progressPercent;
        if (showPct > 0) {
            float fillW = std::max(14.0f, (kWinW - 88) * (showPct / 100.0f));
            Gdiplus::RectF fillRc(44, 228, fillW, 12);
            Gdiplus::LinearGradientBrush progGrad(Gdiplus::PointF(44, 228), Gdiplus::PointF(44 + fillW, 228), accentVivid, accentLight);
            DrawRoundRect(g, fillRc, 6.0f, &progGrad);
        }

        // Changed files log box
        Gdiplus::SolidBrush logBg(inputCol);
        DrawRoundRect(g, Gdiplus::RectF(44, 256, kWinW - 88, 152), 10.0f, &logBg, &borderPen);
        g.DrawString(L"Заменяемые / проверяемые файлы:", -1, &smallFont, Gdiplus::RectF(56, 264, 340, 20), &sfVC, &subBrush);

        float y = 288.0f;
        size_t start = g_app.changedFiles.size() > 6 ? g_app.changedFiles.size() - 6 : 0;
        if (g_app.changedFiles.empty()) {
            g.DrawString(L"• Ожидание списка изменений...", -1, &monoFont, Gdiplus::RectF(58, y, kWinW - 120, 20), &sfVC, &subBrush);
        } else {
            for (size_t i = start; i < g_app.changedFiles.size(); ++i) {
                std::wstring line = L"↻  " + g_app.changedFiles[i];
                g.DrawString(line.c_str(), -1, &monoFont, Gdiplus::RectF(58, y, kWinW - 120, 19), &sfVC, &whiteBrush);
                y += 19.0f;
            }
        }
    } else if (g_app.page == PageState::UpdateReady || g_app.page == PageState::UpToDate) {
        Gdiplus::SolidBrush stateBadge(g_app.page == PageState::UpdateReady
                                       ? (g_app.remote.isHotfix ? amberCol : accentVivid)
                                       : greenCol);
        g.FillEllipse(&stateBadge, 44, 194, 38, 38);
        g.DrawString(g_app.page == PageState::UpdateReady ? L"↑" : L"✓", -1, &titleFont, Gdiplus::RectF(44, 194, 38, 38), &sfCenter, &whiteBrush);

        std::wstring cardTitle = (g_app.page == PageState::UpdateReady)
            ? (g_app.remote.isHotfix ? (L"Доступно исправление (v" + g_app.remote.version + L")")
                                     : (L"Доступно обновление " + g_app.remote.version))
            : L"Все файлы лаунчера актуальны";
        g.DrawString(cardTitle.c_str(), -1, &titleFont, Gdiplus::RectF(94, 192, kWinW - 140, 24), &sfVC, &whiteBrush);
        g.DrawString(g_app.remote.summaryText.c_str(), -1, &smallFont, Gdiplus::RectF(94, 214, kWinW - 140, 20), &sfVC, &subBrush);

        Gdiplus::SolidBrush listBg(inputCol);
        DrawRoundRect(g, Gdiplus::RectF(44, 248, kWinW - 88, 160), 10.0f, &listBg, &borderPen);
        const wchar_t *hdrTxt = (g_app.page == PageState::UpdateReady)
            ? L"Файлы, которые будут заменены при обновлении:"
            : L"Проверка целостности по SHA-256 и релизу GitHub завершена:";
        g.DrawString(hdrTxt, -1, &smallFont, Gdiplus::RectF(56, 256, 520, 20), &sfVC, &subBrush);

        float y = 280.0f;
        const auto &lst = g_app.remote.changedFiles;
        if (lst.empty()) {
            g.DrawString(L"• Повреждённых или устаревших файлов не обнаружено.", -1, &monoFont, Gdiplus::RectF(58, y, kWinW - 120, 20), &sfVC, &whiteBrush);
        } else {
            size_t cap = std::min<size_t>(lst.size(), 6);
            for (size_t i = 0; i < cap; ++i) {
                std::wstring line = L"↻  " + lst[i];
                g.DrawString(line.c_str(), -1, &monoFont, Gdiplus::RectF(58, y, kWinW - 120, 19), &sfVC, &whiteBrush);
                y += 19.0f;
            }
            if (lst.size() > 6) {
                std::wstring more = L"... и ещё " + std::to_wstring(lst.size() - 6) + L" файл(ов)";
                g.DrawString(more.c_str(), -1, &smallFont, Gdiplus::RectF(58, y, kWinW - 120, 19), &sfVC, &subBrush);
            }
        }

        // Primary & Secondary buttons
        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top),
                         static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 3 ? accentVivid : accentCol);
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        const wchar_t *pTxt = (g_app.page == PageState::UpdateReady)
            ? (g_app.remote.isHotfix ? L"Исправить и обновить" : L"Скачать и обновить")
            : L"Принудительно обновить";
        g.DrawString(pTxt, -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);

        Gdiplus::RectF sRc(static_cast<float>(kRcSecondaryBtn.left), static_cast<float>(kRcSecondaryBtn.top),
                         static_cast<float>(kRcSecondaryBtn.right - kRcSecondaryBtn.left), static_cast<float>(kRcSecondaryBtn.bottom - kRcSecondaryBtn.top));
        Gdiplus::SolidBrush sBg(g_app.hoverId == 4 ? Gdiplus::Color(255, 42, 49, 62) : inputCol);
        DrawRoundRect(g, sRc, 10.0f, &sBg, &borderPen);
        g.DrawString(L"Запустить лаунчер", -1, &bodyFont, sRc, &sfCenter, &whiteBrush);
    } else if (g_app.page == PageState::Done) {
        Gdiplus::SolidBrush okCircle(greenCol);
        g.FillEllipse(&okCircle, 46, 200, 44, 44);
        g.DrawString(L"✓", -1, &h1Font, Gdiplus::RectF(46, 200, 44, 44), &sfCenter, &whiteBrush);
        g.DrawString(L"Обновление успешно установлено!", -1, &h1Font, Gdiplus::RectF(104, 202, 540, 26), &sfVC, &whiteBrush);
        std::wstring dMsg = L"Обновлено файлов: " + std::to_wstring(g_app.changedFiles.size());
        g.DrawString(dMsg.c_str(), -1, &bodyFont, Gdiplus::RectF(104, 232, 540, 22), &sfVC, &subBrush);

        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top),
                         static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 3 ? accentVivid : accentCol);
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        g.DrawString(L"Запустить лаунчер", -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);
    } else if (g_app.page == PageState::Error) {
        Gdiplus::SolidBrush errCircle(redCol);
        g.FillEllipse(&errCircle, 46, 200, 44, 44);
        g.DrawString(L"!", -1, &h1Font, Gdiplus::RectF(46, 200, 44, 44), &sfCenter, &whiteBrush);
        g.DrawString(L"Не удалось выполнить обновление", -1, &h1Font, Gdiplus::RectF(104, 202, 560, 26), &sfVC, &whiteBrush);
        g.DrawString(g_app.errorText.c_str(), -1, &bodyFont, Gdiplus::RectF(104, 240, 580, 160), nullptr, &subBrush);

        Gdiplus::RectF pRc(static_cast<float>(kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.top),
                         static_cast<float>(kRcPrimaryBtn.right - kRcPrimaryBtn.left), static_cast<float>(kRcPrimaryBtn.bottom - kRcPrimaryBtn.top));
        Gdiplus::SolidBrush pBg(g_app.hoverId == 3 ? accentVivid : accentCol);
        DrawRoundRect(g, pRc, 10.0f, &pBg);
        g.DrawString(L"Закрыть", -1, &boldBtnFont, pRc, &sfCenter, &whiteBrush);
    }

    Gdiplus::StringFormat sfPath;
    sfPath.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfPath.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sfPath.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);
    g.DrawString(L"Папка:", -1, &smallFont, Gdiplus::RectF(28, kWinH - 54, 48, 22), &sfVC, &subBrush);
    g.DrawString(g_app.targetDir.c_str(), -1, &smallFont, Gdiplus::RectF(76, kWinH - 54, 226, 22), &sfPath, &subBrush);

    g.DrawRectangle(&borderPen, 0, 0, kWinW - 1, kWinH - 1);
}

int HitTestCustom(POINT pt) {
    if ((!g_app.workerBusy.load() || g_app.page != PageState::Applying) && PtInRect(&kRcCloseBtn, pt)) return 1;
    if (PtInRect(&kRcMinBtn, pt)) return 2;
    if (g_app.page == PageState::UpdateReady || g_app.page == PageState::UpToDate) {
        if (PtInRect(&kRcPrimaryBtn, pt)) return 3;
        if (PtInRect(&kRcSecondaryBtn, pt)) return 4;
    } else if (g_app.page == PageState::Done || g_app.page == PageState::Error) {
        if (PtInRect(&kRcPrimaryBtn, pt)) return 3;
    }
    return 0;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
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
            g_app.closeRequested = true;
            PostQuitMessage(0);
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
        if (g_app.page == PageState::UpdateReady || g_app.page == PageState::UpToDate) {
            if (hit == 3) {
                g_app.page = PageState::Applying;
                g_app.progressPercent = 2;
                g_app.statusText = L"Запуск загрузки обновления...";
                g_app.changedFiles = g_app.remote.changedFiles;
                g_app.workerBusy = true;
                InvalidateRect(hwnd, nullptr, FALSE);
                std::thread(RunDownloadAndStageWorker).detach();
            } else if (hit == 4) {
                LaunchMainLauncher();
                PostQuitMessage(0);
            }
        } else if (g_app.page == PageState::Done) {
            if (hit == 3) {
                LaunchMainLauncher();
                PostQuitMessage(0);
            }
        } else if (g_app.page == PageState::Error) {
            if (hit == 3) PostQuitMessage(0);
        }
        return 0;
    }
    case WM_UPD_PROGRESS: {
        auto *pm = reinterpret_cast<ProgressMsg *>(lParam);
        if (pm) {
            g_app.progressPercent = pm->percent;
            g_app.statusText = pm->status;
            if (!pm->files.empty()) g_app.changedFiles = pm->files;
            delete pm;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_UPD_CHECKED: {
        g_app.workerBusy = false;
        auto *r = reinterpret_cast<RemoteReleaseInfo *>(lParam);
        if (r) {
            g_app.remote = *r;
            delete r;
            if (!g_app.remote.valid) {
                g_app.page = PageState::Error;
                g_app.errorText = g_app.remote.errorText.empty() ? L"Ошибка проверки обновлений." : g_app.remote.errorText;
            } else {
                g_app.targetVersion = g_app.remote.version;
                g_app.isHotfix = g_app.remote.isHotfix;
                g_app.page = g_app.remote.hasUpdate ? PageState::UpdateReady : PageState::UpToDate;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_UPD_DONE: {
        g_app.workerBusy = false;
        auto *err = reinterpret_cast<std::wstring *>(lParam);
        if (wParam != 0) {
            if (g_app.relaunchAfter) {
                LaunchMainLauncher();
                if (err) delete err;
                PostQuitMessage(0);
                return 0;
            }
            g_app.page = PageState::Done;
        } else {
            g_app.page = PageState::Error;
            g_app.errorText = err ? *err : L"Неизвестная ошибка обновления";
        }
        if (err) delete err;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--apply") g_app.mode = Mode::Apply;
        else if (a == L"--relaunch") g_app.relaunchAfter = true;
        else if (a == L"--pid" && i + 1 < argc) g_app.targetPid = static_cast<DWORD>(_wtoi(argv[++i]));
        else if (a == L"--target" && i + 1 < argc) g_app.targetDir = argv[++i];
        else if (a == L"--zip" && i + 1 < argc) g_app.zipPath = argv[++i];
        else if (a == L"--meta" && i + 1 < argc) g_app.metaTempPath = argv[++i];
        else if (a == L"--version" && i + 1 < argc) g_app.targetVersion = argv[++i];
        else if (a == L"--hotfix" && i + 1 < argc) g_app.isHotfix = (_wtoi(argv[++i]) != 0);
    }
    if (argv) LocalFree(argv);

    if (g_app.targetDir.empty()) {
        wchar_t selfPath[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
        std::wstring sp = selfPath;
        size_t sl = sp.find_last_of(L"\\/");
        g_app.targetDir = (sl != std::wstring::npos) ? sp.substr(0, sl) : L".";
    }
    g_app.targetDir = TrimBackslashes(g_app.targetDir);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);

    g_app.appIconLarge = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    g_app.appIconSmall = static_cast<HICON>(LoadImageW(hInst, L"IDI_ICON1", IMAGE_ICON, 24, 24, LR_DEFAULTCOLOR));
    if (!g_app.appIconLarge) g_app.appIconLarge = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    if (!g_app.appIconSmall) g_app.appIconSmall = g_app.appIconLarge;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"GruppasUpdaterWndClass";
    wc.hIcon = g_app.appIconLarge;
    wc.hIconSm = g_app.appIconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);

    int sx = (GetSystemMetrics(SM_CXSCREEN) - kWinW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - kWinH) / 2;
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Gruppas RP Launcher — Обновление",
                                WS_POPUP | WS_CLIPCHILDREN, sx, sy, kWinW, kWinH,
                                nullptr, nullptr, hInst, nullptr);
    g_app.hwnd = hwnd;

    DWORD cornerPref = 2;
    DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));

    if (g_app.mode == Mode::Apply) {
        g_app.page = PageState::Applying;
        g_app.statusText = L"Пожалуйста, подождите, идёт подготовка...";
        g_app.workerBusy = true;
        ShowWindow(hwnd, nCmdShow);
        UpdateWindow(hwnd);
        std::thread(RunApplyWorker).detach();
    } else {
        g_app.page = PageState::Checking;
        g_app.statusText = L"Проверка обновлений и целостности файлов на GitHub...";
        g_app.workerBusy = true;
        ShowWindow(hwnd, nCmdShow);
        UpdateWindow(hwnd);
        std::thread(RunCheckWorker).detach();
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Gdiplus::GdiplusShutdown(gdiToken);
    CoUninitialize();
    return 0;
}
