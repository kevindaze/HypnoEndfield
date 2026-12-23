#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace EaiUpdater {

inline constexpr const wchar_t* kWorkerOriginW = L"https://eaidl.eyaidayo.org";
inline constexpr const char* kWorkerOriginA = "https://eaidl.eyaidayo.org";
inline constexpr const wchar_t* kWorkerLoginUrl = L"https://eaidl.eyaidayo.org/api/login";
inline constexpr const wchar_t* kWorkerFilesUrl = L"https://eaidl.eyaidayo.org/api/files";
inline constexpr const wchar_t* kDownloadSiteUrl = L"https://eaidl.eyaidayo.org";
inline constexpr const wchar_t* kSessionCookieFileName = L"updater-session.json";

struct SemVer {
 int major = 0;
 int minor = 0;
 int patch = 0;
 std::string suffix;
 bool valid = false;
};

inline std::string TrimAscii(std::string_view raw) {
 size_t start = 0;
 while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) ++start;
 size_t end = raw.size();
 while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) --end;
 return std::string(raw.substr(start, end - start));
}

inline std::string LowerAscii(std::string_view raw) {
 std::string out(raw);
 for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
 return out;
}

inline void WipeString(std::string& s) {
 if (!s.empty()) {
  SecureZeroMemory(s.data(), s.size());
  s.clear();
 }
}

inline void WipeWideString(std::wstring& s) {
 if (!s.empty()) {
  SecureZeroMemory(s.data(), s.size() * sizeof(wchar_t));
  s.clear();
 }
}

inline std::wstring Utf8ToWide(std::string_view s) {
 if (s.empty()) return {};
 int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
 if (n <= 0) return {};
 std::wstring out(static_cast<size_t>(n), L'\0');
 MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
 return out;
}

inline std::string WideToUtf8(std::wstring_view s) {
 if (s.empty()) return {};
 int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
 if (n <= 0) return {};
 std::string out(static_cast<size_t>(n), '\0');
 WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
 return out;
}

inline SemVer ParseVersion(std::string_view raw) {
 SemVer out{};
 std::string s = TrimAscii(raw);
 if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
 if (s.empty()) return out;

 size_t pos = 0;
 auto readPart = [&](int& value) -> bool {
  if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return false;
  int v = 0;
  while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
   if (v > 100000) return false;
   v = v * 10 + (s[pos] - '0');
   ++pos;
  }
  value = v;
  return true;
 };

 if (!readPart(out.major)) return out;
 if (pos < s.size() && s[pos] == '.') {
  ++pos;
  if (!readPart(out.minor)) return out;
 }
 if (pos < s.size() && s[pos] == '.') {
  ++pos;
  if (!readPart(out.patch)) return out;
 }
 if (pos < s.size()) {
  if (s[pos] == '-' || s[pos] == '_' || s[pos] == ' ') {
   out.suffix = LowerAscii(TrimAscii(std::string_view(s).substr(pos + 1)));
  } else {
   return SemVer{};
  }
 }
 out.valid = true;
 return out;
}

inline bool IsNewerVersion(std::string_view current, std::string_view candidate) {
 const auto cur = ParseVersion(current);
 const auto cand = ParseVersion(candidate);
 if (!cur.valid || !cand.valid) return false;
 if (cand.major != cur.major) return cand.major > cur.major;
 if (cand.minor != cur.minor) return cand.minor > cur.minor;
 if (cand.patch != cur.patch) return cand.patch > cur.patch;
 if (cur.suffix.empty() != cand.suffix.empty()) return cand.suffix.empty();
 return false;
}

inline bool IsValidSessionCookieValue(std::string_view value) {
 if (value.empty() || value.size() > 2048) return false;
 for (unsigned char c : value) {
  if (c <= 0x20 || c >= 0x7F || c == ';' || c == '"' || c == '\\' || c == ',') return false;
 }
 return true;
}

inline std::string ExtractSessionCookieFromSetCookie(std::string_view setCookieHeader) {
 const size_t semi = setCookieHeader.find(';');
 const std::string firstPair = TrimAscii(semi == std::string_view::npos ? setCookieHeader : setCookieHeader.substr(0, semi));
 const size_t eq = firstPair.find('=');
 if (eq == std::string::npos) return {};
 const std::string name = LowerAscii(TrimAscii(std::string_view(firstPair).substr(0, eq)));
 if (name != "eai_session") return {};
 const std::string val = TrimAscii(std::string_view(firstPair).substr(eq + 1));
 return IsValidSessionCookieValue(val) ? val : std::string{};
}

inline std::wstring BuildSessionCookieHeader(std::string_view sessionCookie) {
 if (!IsValidSessionCookieValue(sessionCookie)) return {};
 return L"Cookie: eai_session=" + Utf8ToWide(sessionCookie) + L"\r\n";
}

inline std::string LoadSessionCookie(const std::filesystem::path& sessionPath) {
 namespace fs = std::filesystem;
 std::error_code ec;
 if (sessionPath.empty() || !fs::is_regular_file(sessionPath, ec)) return {};
 const auto sz = fs::file_size(sessionPath, ec);
 if (ec || sz == 0 || sz > 8192) return {};
 try {
  std::ifstream in(sessionPath, std::ios::binary);
  const auto j = nlohmann::json::parse(in);
  if (!j.is_object()) return {};
  const std::string val = TrimAscii(j.value("eai_session", std::string{}));
  return IsValidSessionCookieValue(val) ? val : std::string{};
 } catch (...) {
  return {};
 }
}

inline bool SaveSessionCookie(const std::filesystem::path& sessionPath, std::string_view sessionCookie) {
 namespace fs = std::filesystem;
 if (sessionPath.empty() || !IsValidSessionCookieValue(sessionCookie)) return false;
 std::error_code ec;
 fs::create_directories(sessionPath.parent_path(), ec);
 auto tmp = sessionPath;
 tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
 try {
  std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
  out << nlohmann::json{{"eai_session", std::string(sessionCookie)}}.dump(2);
  out.flush();
  out.close();
  if (!out) {
   fs::remove(tmp, ec);
   return false;
  }
 } catch (...) {
  fs::remove(tmp, ec);
  return false;
 }
 if (!MoveFileExW(tmp.c_str(), sessionPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
  fs::remove(tmp, ec);
  return false;
 }
 return true;
}

inline void ClearSessionCookie(const std::filesystem::path& sessionPath) {
 std::error_code ec;
 if (!sessionPath.empty()) std::filesystem::remove(sessionPath, ec);
}

struct ReleaseInfo {
 std::string version;
 std::string tag;
 std::string htmlUrl;
 std::string downloadUrl;
 std::string assetName;
 std::string notes;
 std::string commit;
 std::string uploadedAt;
 uint64_t assetSize = 0;
 bool valid = false;
};

inline std::string ResolveWorkerDownloadUrl(std::string_view rawUrl, std::string_view origin = kWorkerOriginA) {
 const std::string url = TrimAscii(rawUrl);
 if (url.empty()) return {};
 // Reject control characters or whitespace inside URL
 for (unsigned char c : url) {
  if (c <= 0x20 || c >= 0x7F) return {};
 }
 if (url.starts_with("/")) {
  // Reject protocol-relative URLs ("//evil.com/...")
  if (url.starts_with("//")) return {};
  std::string base(origin);
  while (!base.empty() && base.back() == '/') base.pop_back();
  return base + url;
 }
 // Only allow same-origin HTTPS URLs so the session cookie is never sent elsewhere.
 std::string expectedPrefix(origin);
 while (!expectedPrefix.empty() && expectedPrefix.back() == '/') expectedPrefix.pop_back();
 expectedPrefix += "/";
 if (LowerAscii(url).starts_with(LowerAscii(expectedPrefix))) {
  return url;
 }
 return {};
}

inline bool ParseWorkerFilesResponse(const nlohmann::json& j,
                                     ReleaseInfo& out,
                                     std::string_view origin = kWorkerOriginA) {
 out = {};
 if (!j.is_object() || !j.value("ok", false)) return false;
 if (!j.contains("latestBuild") || !j["latestBuild"].is_object()) return false;
 const auto& b = j["latestBuild"];

 const std::string rawVer = TrimAscii(b.value("version", std::string{}));
 const auto parsed = ParseVersion(rawVer);
 if (!parsed.valid) return false;
 out.version = std::to_string(parsed.major) + "." + std::to_string(parsed.minor) + "." + std::to_string(parsed.patch);
 if (!parsed.suffix.empty()) out.version += "-" + parsed.suffix;
 out.tag = "v" + out.version;

 out.assetName = TrimAscii(b.value("filename", std::string{}));
 if (b.contains("size") && b["size"].is_number_unsigned()) {
  out.assetSize = b["size"].get<uint64_t>();
 } else if (b.contains("size") && b["size"].is_number_integer()) {
  const auto v = b["size"].get<int64_t>();
  out.assetSize = v > 0 ? static_cast<uint64_t>(v) : 0;
 }
 out.commit = TrimAscii(b.value("commit", std::string{}));
 out.uploadedAt = TrimAscii(b.value("uploadedAt", std::string{}));

 const std::string rawDownload = b.value("downloadUrl", std::string{});
 out.downloadUrl = ResolveWorkerDownloadUrl(rawDownload, origin);
 if (out.downloadUrl.empty()) return false;

 out.htmlUrl = std::string(origin);

 std::string notes = b.value("notes", std::string{});
 if (notes.size() > 900) {
  size_t cut = 900;
  while (cut > 0 && (static_cast<unsigned char>(notes[cut]) & 0xC0) == 0x80) --cut;
  notes.resize(cut);
  notes += "...";
 }
 out.notes = std::move(notes);
 out.valid = true;
 return true;
}

inline std::wstring LowerWide(std::wstring s) {
 for (wchar_t& c : s) {
  if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
 }
 return s;
}

// Strict file-preservation rule for in-place updates:
// - Never allow path traversal ("..") or absolute paths.
// - Never touch user-installed appearance mods or EFMI bridge files under mod/.
// - DO allow updating the bundled "mod/Ryu Endmin EFMI/" directory.
// - Never overwrite live runtime logs or temporary .eai-live-buffer sidecars.
inline bool ShouldUpdateRelativePath(const std::filesystem::path& rel) {
 if (rel.empty() || rel.is_absolute()) return false;
 std::vector<std::wstring> parts;
 for (const auto& part : rel) {
  const auto w = part.wstring();
  if (w.empty() || w == L".") continue;
  if (w == L"..") return false;
  parts.push_back(LowerWide(w));
 }
 if (parts.empty()) return false;

 const auto& leaf = parts.back();
 if (leaf.ends_with(L".log") || leaf.ends_with(L".eai-live-buffer")) return false;

 if (parts[0] == L"mod") {
  return parts.size() >= 2 && parts[1] == L"ryu endmin efmi";
 }
 return true;
}

inline std::filesystem::path ResolveStagedPackageRoot(const std::filesystem::path& extractDir) {
 namespace fs = std::filesystem;
 std::error_code ec;
 auto looksValid = [&](const fs::path& dir) {
  return fs::is_regular_file(dir / L"module.json", ec) &&
         fs::is_regular_file(dir / L"EAI.Launcher.exe", ec) &&
         fs::is_regular_file(dir / L"native" / L"windows-x64" / L"Endfield.Interaction.dll", ec);
 };
 if (looksValid(extractDir)) return extractDir;
 fs::path candidate;
 int dirCount = 0;
 for (const auto& entry : fs::directory_iterator(extractDir, ec)) {
  if (entry.is_directory(ec)) {
   ++dirCount;
   candidate = entry.path();
  }
 }
 if (dirCount == 1 && looksValid(candidate)) return candidate;
 return {};
}

inline bool CopyFileWithRetry(const std::filesystem::path& src,
                              const std::filesystem::path& dst,
                              int maxRetries = 40) {
 namespace fs = std::filesystem;
 std::error_code ec;
 fs::create_directories(dst.parent_path(), ec);
 auto tmp = dst;
 tmp += L".eai-upd-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
 for (int attempt = 0; attempt < maxRetries; ++attempt) {
  if (CopyFileW(src.c_str(), tmp.c_str(), FALSE)) {
   if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    return true;
   }
   DeleteFileW(tmp.c_str());
  }
  Sleep(100);
 }
 return false;
}

inline bool ApplyStagedFiles(const std::filesystem::path& stagedRoot,
                             const std::filesystem::path& targetRoot,
                             std::string& outError,
                             const std::filesystem::path& backupDir = {}) {
 namespace fs = std::filesystem;
 outError.clear();
 std::error_code ec;
 const auto root = ResolveStagedPackageRoot(stagedRoot);
 if (root.empty()) {
  outError = "更新檔內容不完整（缺少 module.json、EAI.Launcher.exe 或核心 DLL）";
  return false;
 }

 // Best-effort backup of existing runtime files (excluding mod/ and logs) before replacing.
 if (!backupDir.empty()) {
  fs::create_directories(backupDir, ec);
  for (const auto& relStr : {
        fs::path(L"module.json"),
        fs::path(L"EAI.Launcher.exe"),
        fs::path(L"native") / L"windows-x64" / L"Endfield.Interaction.dll"}) {
   const auto cur = targetRoot / relStr;
   if (fs::is_regular_file(cur, ec)) {
    const auto dst = backupDir / relStr;
    fs::create_directories(dst.parent_path(), ec);
    CopyFileW(cur.c_str(), dst.c_str(), FALSE);
   }
  }
 }

 for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
  if (ec) {
   outError = "讀取解壓檔案失敗";
   return false;
  }
  if (!entry.is_regular_file(ec)) continue;
  const auto rel = fs::relative(entry.path(), root, ec);
  if (ec || !ShouldUpdateRelativePath(rel)) continue;
  const auto dst = targetRoot / rel;
  if (!CopyFileWithRetry(entry.path(), dst)) {
   auto u8 = rel.u8string();
   outError = "無法寫入檔案（可能被遊戲或其他程式佔用）：" + std::string(u8.begin(), u8.end());
   return false;
  }
 }
 return true;
}

inline bool IsProcessRunning(const wchar_t* exeName) {
 HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
 if (snap == INVALID_HANDLE_VALUE) return false;
 PROCESSENTRY32W pe{sizeof(pe)};
 bool found = false;
 if (Process32FirstW(snap, &pe)) {
  do {
   if (_wcsicmp(pe.szExeFile, exeName) == 0) {
    found = true;
    break;
   }
  } while (Process32NextW(snap, &pe));
 }
 CloseHandle(snap);
 return found;
}

inline HINTERNET OpenWinHttpSession(const wchar_t* userAgent) {
 HINTERNET h = WinHttpOpen(userAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                           WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
 if (!h) {
  h = WinHttpOpen(userAgent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
 }
 return h;
}

struct ScopedWinHttp {
 HINTERNET handle = nullptr;
 explicit ScopedWinHttp(HINTERNET h = nullptr) : handle(h) {}
 ~ScopedWinHttp() { if (handle) WinHttpCloseHandle(handle); }
 ScopedWinHttp(const ScopedWinHttp&) = delete;
 ScopedWinHttp& operator=(const ScopedWinHttp&) = delete;
};

inline bool CrackHttpsUrl(const std::wstring& url,
                          std::wstring& outHost,
                          INTERNET_PORT& outPort,
                          std::wstring& outPath) {
 URL_COMPONENTSW comp{sizeof(comp)};
 wchar_t hostBuf[512]{};
 wchar_t pathBuf[2048]{};
 comp.lpszHostName = hostBuf;
 comp.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
 comp.lpszUrlPath = pathBuf;
 comp.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));
 if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &comp)) return false;
 if (comp.nScheme != INTERNET_SCHEME_HTTPS) return false;
 outHost.assign(comp.lpszHostName, comp.dwHostNameLength);
 outPort = comp.nPort;
 outPath.assign(comp.lpszUrlPath, comp.dwUrlPathLength);
 if (outPath.empty()) outPath = L"/";
 return !outHost.empty();
}

enum class AuthHttpStatus {
 Ok,
 Unauthorized,
 Error,
};

inline AuthHttpStatus LoginWorkerSession(const std::string& password,
                                         const wchar_t* userAgent,
                                         std::string& outSessionCookie,
                                         std::string& outError,
                                         const std::wstring& loginUrl = kWorkerLoginUrl) {
 outSessionCookie.clear();
 outError.clear();
 if (password.empty()) {
  outError = "請輸入存取密碼";
  return AuthHttpStatus::Unauthorized;
 }

 std::wstring host, path;
 INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
 if (!CrackHttpsUrl(loginUrl, host, port, path)) {
  outError = "無效的登入網址";
  return AuthHttpStatus::Error;
 }

 ScopedWinHttp session(OpenWinHttpSession(userAgent));
 if (!session.handle) {
  outError = "無法初始化 Windows 網路模組（WinHTTP）";
  return AuthHttpStatus::Error;
 }
 WinHttpSetTimeouts(session.handle, 8000, 8000, 10000, 15000);
 DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
 WinHttpSetOption(session.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

 ScopedWinHttp connect(WinHttpConnect(session.handle, host.c_str(), port, 0));
 if (!connect.handle) {
  outError = "無法連線至更新站伺服器";
  return AuthHttpStatus::Error;
 }
 ScopedWinHttp request(WinHttpOpenRequest(connect.handle, L"POST", path.c_str(), nullptr,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE));
 if (!request.handle) {
  outError = "無法建立登入請求";
  return AuthHttpStatus::Error;
 }
 DWORD disableCookies = WINHTTP_DISABLE_COOKIES;
 WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disableCookies, sizeof(disableCookies));

 const wchar_t* headers = L"Content-Type: application/json\r\nAccept: application/json\r\n";
 WinHttpAddRequestHeaders(request.handle, headers, static_cast<DWORD>(-1L),
                          WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

 std::string payload = nlohmann::json{{"password", password}}.dump();
 const BOOL sent = WinHttpSendRequest(
  request.handle,
  WINHTTP_NO_ADDITIONAL_HEADERS, 0,
  payload.data(), static_cast<DWORD>(payload.size()),
  static_cast<DWORD>(payload.size()), 0);
 WipeString(payload);
 if (!sent || !WinHttpReceiveResponse(request.handle, nullptr)) {
  outError = "連線更新站失敗或逾時（Win32 " + std::to_string(GetLastError()) + "）";
  return AuthHttpStatus::Error;
 }

 DWORD statusCode = 0;
 DWORD statusSize = sizeof(statusCode);
 WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                     WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
 if (statusCode == 401) {
  outError = "存取密碼錯誤，請確認最新密碼後重試";
  return AuthHttpStatus::Unauthorized;
 }
 if (statusCode != 200) {
  outError = "更新站回傳狀態碼 " + std::to_string(statusCode);
  return AuthHttpStatus::Error;
 }

 // Enumerate all Set-Cookie response headers to extract eai_session.
 for (DWORD idx = 0; idx < 32; ) {
  DWORD curIdx = idx;
  DWORD byteLen = 0;
  WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_SET_COOKIE,
                      WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &byteLen, &curIdx);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || byteLen == 0 || byteLen > 16384) break;
  std::wstring buf(byteLen / sizeof(wchar_t), L'\0');
  curIdx = idx;
  if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_SET_COOKIE,
                           WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &byteLen, &curIdx)) {
   break;
  }
  while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
  const std::string headerUtf8 = WideToUtf8(buf);
  const std::string cookie = ExtractSessionCookieFromSetCookie(headerUtf8);
  if (!cookie.empty()) {
   outSessionCookie = cookie;
   return AuthHttpStatus::Ok;
  }
  idx = curIdx;
 }

 outError = "登入回應缺少有效的 Session 憑證";
 return AuthHttpStatus::Error;
}

inline AuthHttpStatus CheckLatestRelease(const std::string& currentVersion,
                                         const std::string& sessionCookie,
                                         const wchar_t* userAgent,
                                         ReleaseInfo& outRelease,
                                         bool& outHasUpdate,
                                         std::string& outError,
                                         const std::wstring& filesUrl = kWorkerFilesUrl) {
 outRelease = {};
 outHasUpdate = false;
 outError.clear();
 if (!IsValidSessionCookieValue(sessionCookie)) {
  outError = "尚未登入更新站";
  return AuthHttpStatus::Unauthorized;
 }

 std::wstring host, path;
 INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
 if (!CrackHttpsUrl(filesUrl, host, port, path)) {
  outError = "無效的更新網址";
  return AuthHttpStatus::Error;
 }

 ScopedWinHttp session(OpenWinHttpSession(userAgent));
 if (!session.handle) {
  outError = "無法初始化 Windows 網路模組（WinHTTP）";
  return AuthHttpStatus::Error;
 }
 WinHttpSetTimeouts(session.handle, 8000, 8000, 10000, 15000);
 DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
 WinHttpSetOption(session.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

 ScopedWinHttp connect(WinHttpConnect(session.handle, host.c_str(), port, 0));
 if (!connect.handle) {
  outError = "無法連線至更新站伺服器";
  return AuthHttpStatus::Error;
 }
 ScopedWinHttp request(WinHttpOpenRequest(connect.handle, L"GET", path.c_str(), nullptr,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                          WINHTTP_FLAG_SECURE));
 if (!request.handle) {
  outError = "無法建立更新請求";
  return AuthHttpStatus::Error;
 }
 DWORD disableCookies = WINHTTP_DISABLE_COOKIES;
 WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disableCookies, sizeof(disableCookies));

 std::wstring headers = L"Accept: application/json\r\n" + BuildSessionCookieHeader(sessionCookie);
 WinHttpAddRequestHeaders(request.handle, headers.c_str(), static_cast<DWORD>(-1L),
                          WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
 WipeWideString(headers);

 if (!WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
     !WinHttpReceiveResponse(request.handle, nullptr)) {
  outError = "連線更新站失敗或逾時（Win32 " + std::to_string(GetLastError()) + "）";
  return AuthHttpStatus::Error;
 }

 DWORD statusCode = 0;
 DWORD statusSize = sizeof(statusCode);
 WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                     WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
 if (statusCode == 401) {
  outError = "存取憑證已過期或密碼已更新";
  return AuthHttpStatus::Unauthorized;
 }
 if (statusCode != 200) {
  outError = "更新站回傳狀態碼 " + std::to_string(statusCode);
  return AuthHttpStatus::Error;
 }

 std::string body;
 char buffer[16384]{};
 constexpr size_t kMaxBytes = 2 * 1024 * 1024;
 for (;;) {
  DWORD avail = 0;
  if (!WinHttpQueryDataAvailable(request.handle, &avail)) {
   outError = "讀取更新資訊中斷";
   return AuthHttpStatus::Error;
  }
  if (avail == 0) break;
  const DWORD toRead = (std::min)(avail, static_cast<DWORD>(sizeof(buffer)));
  DWORD read = 0;
  if (!WinHttpReadData(request.handle, buffer, toRead, &read) || read == 0) break;
  if (body.size() + read > kMaxBytes) {
   outError = "更新回應超過大小上限";
   return AuthHttpStatus::Error;
  }
  body.append(buffer, read);
 }

 try {
  const auto j = nlohmann::json::parse(body);
  if (!ParseWorkerFilesResponse(j, outRelease)) {
   outError = "無法解析更新站版本資訊";
   return AuthHttpStatus::Error;
  }
  outHasUpdate = IsNewerVersion(currentVersion, outRelease.version);
  return AuthHttpStatus::Ok;
 } catch (...) {
  outError = "更新站回應格式異常";
  return AuthHttpStatus::Error;
 }
}

inline AuthHttpStatus DownloadFileHttps(const std::wstring& url,
                                        const std::filesystem::path& destPath,
                                        const std::string& sessionCookie,
                                        const wchar_t* userAgent,
                                        uint64_t expectedBytes,
                                        std::atomic<int>& progressPercent,
                                        std::string& outError) {
 outError.clear();
 progressPercent.store(0, std::memory_order_relaxed);
 if (!IsValidSessionCookieValue(sessionCookie)) {
  outError = "尚未登入更新站";
  return AuthHttpStatus::Unauthorized;
 }

 std::wstring host, path;
 INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
 if (!CrackHttpsUrl(url, host, port, path)) {
  outError = "無效的下載網址";
  return AuthHttpStatus::Error;
 }

 std::error_code ec;
 std::filesystem::create_directories(destPath.parent_path(), ec);
 constexpr uint64_t kMaxArchiveBytes = 512ull * 1024 * 1024;

 // Up to 3 attempts supporting HTTP Range resume on partial downloads.
 for (int attempt = 0; attempt < 3; ++attempt) {
  uint64_t resumeFrom = 0;
  if (std::filesystem::is_regular_file(destPath, ec)) {
   const auto curSize = std::filesystem::file_size(destPath, ec);
   if (!ec && curSize > 0 && curSize < kMaxArchiveBytes) {
    if (expectedBytes > 0 && curSize == expectedBytes) {
     progressPercent.store(100, std::memory_order_relaxed);
     return AuthHttpStatus::Ok;
    }
    if (expectedBytes == 0 || curSize < expectedBytes) {
     resumeFrom = curSize;
    } else {
     std::filesystem::remove(destPath, ec);
    }
   }
  }

  ScopedWinHttp session(OpenWinHttpSession(userAgent));
  if (!session.handle) {
   outError = "無法初始化 Windows 網路模組";
   return AuthHttpStatus::Error;
  }
  WinHttpSetTimeouts(session.handle, 10000, 15000, 15000, 60000);
  DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
  WinHttpSetOption(session.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

  ScopedWinHttp connect(WinHttpConnect(session.handle, host.c_str(), port, 0));
  if (!connect.handle) {
   outError = "無法連線下載伺服器";
   return AuthHttpStatus::Error;
  }
  ScopedWinHttp request(WinHttpOpenRequest(connect.handle, L"GET", path.c_str(), nullptr,
                                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           WINHTTP_FLAG_SECURE));
  if (!request.handle) {
   outError = "無法建立下載請求";
   return AuthHttpStatus::Error;
  }
  DWORD disableCookies = WINHTTP_DISABLE_COOKIES;
  WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disableCookies, sizeof(disableCookies));

  std::wstring headers = BuildSessionCookieHeader(sessionCookie);
  if (resumeFrom > 0) {
   headers += L"Range: bytes=" + std::to_wstring(resumeFrom) + L"-\r\n";
  }
  WinHttpAddRequestHeaders(request.handle, headers.c_str(), static_cast<DWORD>(-1L),
                           WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
  WipeWideString(headers);

  if (!WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.handle, nullptr)) {
   outError = "下載連線失敗（Win32 " + std::to_string(GetLastError()) + "）";
   continue;
  }

  DWORD statusCode = 0;
  DWORD statusSize = sizeof(statusCode);
  WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
  if (statusCode == 401) {
   outError = "存取憑證已過期或密碼已更新";
   return AuthHttpStatus::Unauthorized;
  }
  if (statusCode == 416 && resumeFrom > 0) {
   // Partial file invalid or beyond EOF: reset and retry from byte 0.
   std::filesystem::remove(destPath, ec);
   continue;
  }
  if (statusCode != 200 && statusCode != 206) {
   outError = "下載伺服器回傳狀態碼 " + std::to_string(statusCode);
   return AuthHttpStatus::Error;
  }

  const bool resuming = (statusCode == 206 && resumeFrom > 0);
  uint64_t received = resuming ? resumeFrom : 0;
  uint64_t totalBytes = expectedBytes;
  wchar_t lenBuf[64]{};
  DWORD lenSize = sizeof(lenBuf);
  if (WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_CONTENT_LENGTH,
                          WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSize, WINHTTP_NO_HEADER_INDEX)) {
   const auto parsedLen = _wcstoui64(lenBuf, nullptr, 10);
   if (parsedLen > 0) {
    totalBytes = resuming ? (resumeFrom + parsedLen) : parsedLen;
   }
  }
  if (totalBytes > 0 && received > 0) {
   const int pct = static_cast<int>((std::min<uint64_t>)(99, (received * 100) / totalBytes));
   progressPercent.store(pct, std::memory_order_relaxed);
  }

  std::ofstream out(destPath, std::ios::binary | (resuming ? std::ios::app : std::ios::trunc));
  if (!out) {
   outError = "無法建立暫存下載檔案";
   return AuthHttpStatus::Error;
  }

  std::vector<char> buf(65536);
  bool readFailed = false;
  uint64_t receivedThisAttempt = 0;
  for (;;) {
   DWORD avail = 0;
   if (!WinHttpQueryDataAvailable(request.handle, &avail)) {
    outError = "下載中斷（網路讀取失敗）";
    readFailed = true;
    break;
   }
   if (avail == 0) break;
   const DWORD toRead = (std::min)(avail, static_cast<DWORD>(buf.size()));
   DWORD read = 0;
   if (!WinHttpReadData(request.handle, buf.data(), toRead, &read)) {
    outError = "下載中斷（網路讀取失敗）";
    readFailed = true;
    break;
   }
   if (read == 0) break;
   received += read;
   receivedThisAttempt += read;
   if (received > kMaxArchiveBytes) {
    out.close();
    std::filesystem::remove(destPath, ec);
    outError = "下載檔案超過安全大小上限";
    return AuthHttpStatus::Error;
   }
   out.write(buf.data(), static_cast<std::streamsize>(read));
   if (!out) {
    outError = "寫入暫存下載檔失敗";
    return AuthHttpStatus::Error;
   }
   if (totalBytes > 0) {
    const int pct = static_cast<int>((std::min<uint64_t>)(99, (received * 100) / totalBytes));
    progressPercent.store(pct, std::memory_order_relaxed);
   }
  }
  out.flush();
  out.close();

  if (readFailed) {
   if (receivedThisAttempt > 0) continue; // Resume via Range on next attempt
   return AuthHttpStatus::Error;
  }
  if (totalBytes > 0 && received < totalBytes) {
   outError = "下載未完整，正在嘗試續傳…";
   continue;
  }
  if (received < 1024) {
   std::filesystem::remove(destPath, ec);
   outError = "下載檔案過小或不完整";
   return AuthHttpStatus::Error;
  }
  progressPercent.store(100, std::memory_order_relaxed);
  return AuthHttpStatus::Ok;
 }
 return AuthHttpStatus::Error;
}

inline std::wstring QuoteCmdArg(const std::wstring& value) {
 std::wstring result = L"\"";
 size_t slashes = 0;
 for (wchar_t c : value) {
  if (c == L'\\') {
   ++slashes;
   continue;
  }
  if (c == L'"') {
   result.append(slashes * 2 + 1, L'\\');
   result += c;
  } else {
   result.append(slashes, L'\\');
   result += c;
  }
  slashes = 0;
 }
 result.append(slashes * 2, L'\\');
 result += L'"';
 return result;
}

inline bool ExtractZipArchive(const std::filesystem::path& zipPath,
                              const std::filesystem::path& destDir,
                              std::string& outError) {
 namespace fs = std::filesystem;
 outError.clear();
 std::error_code ec;
 fs::remove_all(destDir, ec);
 fs::create_directories(destDir, ec);

 wchar_t sysDir[MAX_PATH]{};
 if (!GetSystemDirectoryW(sysDir, MAX_PATH)) {
  outError = "無法讀取系統目錄";
  return false;
 }
 const fs::path tarExe = fs::path(sysDir) / L"tar.exe";
 std::wstring cmd;
 std::wstring app;
 if (fs::is_regular_file(tarExe, ec)) {
  app = tarExe.wstring();
  cmd = QuoteCmdArg(app) + L" -xf " + QuoteCmdArg(zipPath.wstring()) + L" -C " + QuoteCmdArg(destDir.wstring());
 } else {
  const fs::path psExe = fs::path(sysDir) / L"WindowsPowerShell" / L"v1.0" / L"powershell.exe";
  if (!fs::is_regular_file(psExe, ec)) {
   outError = "系統缺少解壓縮工具（tar.exe / PowerShell）";
   return false;
  }
  auto escapeSingle = [](std::wstring s) {
   std::wstring r;
   for (wchar_t c : s) {
    if (c == L'\'') r += L"''";
    else r += c;
   }
   return r;
  };
  app = psExe.wstring();
  cmd = QuoteCmdArg(app) + L" -NoProfile -NonInteractive -Command \"Expand-Archive -LiteralPath '" +
        escapeSingle(zipPath.wstring()) + L"' -DestinationPath '" + escapeSingle(destDir.wstring()) + L"' -Force\"";
 }

 STARTUPINFOW si{sizeof(si)};
 si.dwFlags = STARTF_USESHOWWINDOW;
 si.wShowWindow = SW_HIDE;
 PROCESS_INFORMATION pi{};
 if (!CreateProcessW(app.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                     nullptr, destDir.c_str(), &si, &pi)) {
  outError = "無法啟動解壓縮程序（Win32 " + std::to_string(GetLastError()) + "）";
  return false;
 }
 CloseHandle(pi.hThread);
 const DWORD wait = WaitForSingleObject(pi.hProcess, 120000);
 DWORD exitCode = 1;
 if (wait == WAIT_OBJECT_0) {
  GetExitCodeProcess(pi.hProcess, &exitCode);
 } else {
  TerminateProcess(pi.hProcess, 1);
  CloseHandle(pi.hProcess);
  outError = "解壓縮逾時";
  return false;
 }
 CloseHandle(pi.hProcess);
 if (exitCode != 0) {
  outError = "更新壓縮檔解壓失敗（代碼 " + std::to_string(exitCode) + "）";
  return false;
 }
 return true;
}

} // namespace EaiUpdater
