#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "launcher_updater.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
namespace fs = std::filesystem;

void WriteText(const fs::path& p, const std::string& content) {
 fs::create_directories(p.parent_path());
 std::ofstream out(p, std::ios::binary | std::ios::trunc);
 assert(out.good());
 out << content;
}

std::string ReadText(const fs::path& p) {
 std::ifstream in(p, std::ios::binary);
 assert(in.good());
 return std::string(std::istreambuf_iterator<char>(in), {});
}

void TestVersionComparison() {
 using namespace EaiUpdater;
 assert(ParseVersion("4.10.0").valid);
 assert(ParseVersion("v4.10.0").major == 4);
 assert(ParseVersion("v4.10.0").minor == 10);
 assert(ParseVersion("v4.10.0").patch == 0);
 assert(!ParseVersion("").valid);
 assert(!ParseVersion("abc").valid);
 assert(!ParseVersion("4.10.x").valid);

 assert(IsNewerVersion("4.9.1", "4.10.0"));
 assert(IsNewerVersion("4.9.1", "v4.9.2"));
 assert(IsNewerVersion("4.9.1", "5.0.0"));
 assert(IsNewerVersion("4.10.0-beta", "4.10.0"));
 assert(!IsNewerVersion("4.10.0", "4.10.0"));
 assert(!IsNewerVersion("4.10.0", "4.9.9"));
 assert(!IsNewerVersion("4.10.0", "4.10.0-beta"));
 assert(!IsNewerVersion("4.10.0", "invalid"));
}

void TestSessionCookieParsingAndStorage() {
 using namespace EaiUpdater;
 assert(ExtractSessionCookieFromSetCookie("eai_session=tok_abc.123-XYZ; Path=/; HttpOnly; Secure; SameSite=Lax") == "tok_abc.123-XYZ");
 assert(ExtractSessionCookieFromSetCookie("EAI_SESSION=val456; Max-Age=86400") == "val456");
 assert(ExtractSessionCookieFromSetCookie("other_cookie=abc; Path=/").empty());
 assert(ExtractSessionCookieFromSetCookie("eai_session=; Path=/").empty());
 assert(ExtractSessionCookieFromSetCookie("eai_session=bad\r\nheader; Path=/").empty());
 assert(BuildSessionCookieHeader("tok_abc.123") == L"Cookie: eai_session=tok_abc.123\r\n");
 assert(BuildSessionCookieHeader("bad;val").empty());

 const fs::path tempFile = fs::temp_directory_path() / (L"eai-session-test-" + std::to_wstring(GetCurrentProcessId()) + L".json");
 ClearSessionCookie(tempFile);
 assert(LoadSessionCookie(tempFile).empty());
 assert(SaveSessionCookie(tempFile, "session_token_98765"));
 assert(LoadSessionCookie(tempFile) == "session_token_98765");
 // Confirm saved file contains only the session cookie field (never a plaintext password field).
 const auto savedRaw = ReadText(tempFile);
 assert(savedRaw.find("eai_session") != std::string::npos);
 assert(savedRaw.find("password") == std::string::npos);
 ClearSessionCookie(tempFile);
 assert(!fs::exists(tempFile));
 assert(LoadSessionCookie(tempFile).empty());
}

void TestParseWorkerFilesResponse() {
 using namespace EaiUpdater;
 const auto payload = nlohmann::json::parse(R"({
  "ok": true,
  "latestBuild": {
   "version": "4.19.0",
   "filename": "EndfieldAnimationImporter-4.19.0-win-x64.zip",
   "size": 12345678,
   "uploadedAt": "2026-12-17T01:00:00Z",
   "commit": "abcdef1234",
   "notes": "Private worker update notes",
   "downloadUrl": "/download/builds/EndfieldAnimationImporter-4.19.0-win-x64.zip"
  }
 })");
 ReleaseInfo info{};
 assert(ParseWorkerFilesResponse(payload, info));
 assert(info.valid);
 assert(info.version == "4.19.0");
 assert(info.tag == "v4.19.0");
 assert(info.assetName == "EndfieldAnimationImporter-4.19.0-win-x64.zip");
 assert(info.assetSize == 12345678);
 assert(info.downloadUrl == "https://eaidl.eyaidayo.org/download/builds/EndfieldAnimationImporter-4.19.0-win-x64.zip");
 assert(info.htmlUrl == "https://eaidl.eyaidayo.org");
 assert(info.notes == "Private worker update notes");

 // Same-origin absolute HTTPS URL is accepted.
 auto sameOrigin = payload;
 sameOrigin["latestBuild"]["downloadUrl"] = "https://eaidl.eyaidayo.org/download/builds/a.zip";
 assert(ParseWorkerFilesResponse(sameOrigin, info));
 assert(info.downloadUrl == "https://eaidl.eyaidayo.org/download/builds/a.zip");

 // Off-origin, protocol-relative, and HTTP URLs must be rejected so cookie never leaks.
 auto offOrigin = payload;
 offOrigin["latestBuild"]["downloadUrl"] = "https://evil.example.com/a.zip";
 assert(!ParseWorkerFilesResponse(offOrigin, info));

 auto protoRel = payload;
 protoRel["latestBuild"]["downloadUrl"] = "//evil.example.com/a.zip";
 assert(!ParseWorkerFilesResponse(protoRel, info));

 auto insecure = payload;
 insecure["latestBuild"]["downloadUrl"] = "http://eaidl.eyaidayo.org/download/builds/a.zip";
 assert(!ParseWorkerFilesResponse(insecure, info));

 // ok: false rejected.
 auto notOk = payload;
 notOk["ok"] = false;
 assert(!ParseWorkerFilesResponse(notOk, info));
}

void TestShouldUpdateRelativePath() {
 using namespace EaiUpdater;
 // Core runtime & bundled Ryu allowed
 assert(ShouldUpdateRelativePath(fs::path(L"EAI.Launcher.exe")));
 assert(ShouldUpdateRelativePath(fs::path(L"module.json")));
 assert(ShouldUpdateRelativePath(fs::path(L"native") / L"windows-x64" / L"Endfield.Interaction.dll"));
 assert(ShouldUpdateRelativePath(fs::path(L"ui") / L"overlay.js"));
 assert(ShouldUpdateRelativePath(fs::path(L"mod") / L"Ryu Endmin EFMI" / L"mod.ini"));
 assert(ShouldUpdateRelativePath(fs::path(L"mod") / L"Ryu Endmin EFMI" / L"Textures" / L"RyuDiffuse00.dds"));
 assert(ShouldUpdateRelativePath(fs::path(L"MOD") / L"ryu endmin efmi" / L"mod.ini"));

 // User appearance mods & EFMI bridge files must NEVER be overwritten
 assert(!ShouldUpdateRelativePath(fs::path(L"mod") / L"ChenQianYu" / L"mod.ini"));
 assert(!ShouldUpdateRelativePath(fs::path(L"mod") / L"EndminDihOut" / L"mod.ini"));
 assert(!ShouldUpdateRelativePath(fs::path(L"mod") / L"BEM.ExternalControls.ini"));
 assert(!ShouldUpdateRelativePath(fs::path(L"mod") / L"readme.txt"));

 // Path traversal, absolute paths, logs, and live buffers blocked
 assert(!ShouldUpdateRelativePath(fs::path(L"..") / L"outside.exe"));
 assert(!ShouldUpdateRelativePath(fs::path(L"native") / L".." / L"evil.dll"));
 assert(!ShouldUpdateRelativePath(fs::path(L"C:\\Windows\\win.ini")));
 assert(!ShouldUpdateRelativePath(fs::path(L"Interaction.Diagnostics.log")));
 assert(!ShouldUpdateRelativePath(fs::path(L"runtime") / L"foo.eai-live-buffer"));
}

void TestApplyStagedFilesEndToEnd() {
 using namespace EaiUpdater;
 const fs::path tempRoot = fs::temp_directory_path() / (L"eai-updater-test-" + std::to_wstring(GetCurrentProcessId()));
 std::error_code ec;
 fs::remove_all(tempRoot, ec);

 const fs::path targetDir = tempRoot / L"target";
 const fs::path stageWrap = tempRoot / L"staged";
 const fs::path stageNested = stageWrap / L"EndfieldAnimationImporter";
 const fs::path backupDir = tempRoot / L"backup";

 // Existing installation
 WriteText(targetDir / L"module.json", R"({"version":"4.18.2"})");
 WriteText(targetDir / L"EAI.Launcher.exe", "old-launcher");
 WriteText(targetDir / L"native" / L"windows-x64" / L"Endfield.Interaction.dll", "old-dll");
 WriteText(targetDir / L"mod" / L"Ryu Endmin EFMI" / L"mod.ini", "old-ryu-ini");
 WriteText(targetDir / L"mod" / L"ChenQianYu" / L"mod.ini", "user-chen-mod");
 WriteText(targetDir / L"mod" / L"BEM.ExternalControls.ini", "user-efmi-bridge");

 // Staged new release (inside single nested directory)
 WriteText(stageNested / L"module.json", R"({"version":"4.19.0"})");
 WriteText(stageNested / L"EAI.Launcher.exe", "new-launcher");
 WriteText(stageNested / L"native" / L"windows-x64" / L"Endfield.Interaction.dll", "new-dll");
 WriteText(stageNested / L"ui" / L"panel.js", "new-ui-panel");
 WriteText(stageNested / L"mod" / L"Ryu Endmin EFMI" / L"mod.ini", "new-ryu-ini");
 WriteText(stageNested / L"mod" / L"Ryu Endmin EFMI" / L"Textures" / L"RyuDiffuse00.dds", "new-ryu-dds");
 WriteText(stageNested / L"mod" / L"OtherBundledMod" / L"mod.ini", "should-not-copy");
 WriteText(stageNested / L"launch.log", "should-not-copy-log");

 assert(ResolveStagedPackageRoot(stageWrap) == stageNested);

 std::string err;
 const bool applied = ApplyStagedFiles(stageWrap, targetDir, err, backupDir);
 assert(applied);
 assert(err.empty());

 // Updated runtime + Ryu
 assert(ReadText(targetDir / L"module.json") == R"({"version":"4.19.0"})");
 assert(ReadText(targetDir / L"EAI.Launcher.exe") == "new-launcher");
 assert(ReadText(targetDir / L"native" / L"windows-x64" / L"Endfield.Interaction.dll") == "new-dll");
 assert(ReadText(targetDir / L"ui" / L"panel.js") == "new-ui-panel");
 assert(ReadText(targetDir / L"mod" / L"Ryu Endmin EFMI" / L"mod.ini") == "new-ryu-ini");
 assert(ReadText(targetDir / L"mod" / L"Ryu Endmin EFMI" / L"Textures" / L"RyuDiffuse00.dds") == "new-ryu-dds");

 // Preserved user mods & rejected unexpected files
 assert(ReadText(targetDir / L"mod" / L"ChenQianYu" / L"mod.ini") == "user-chen-mod");
 assert(ReadText(targetDir / L"mod" / L"BEM.ExternalControls.ini") == "user-efmi-bridge");
 assert(!fs::exists(targetDir / L"mod" / L"OtherBundledMod"));
 assert(!fs::exists(targetDir / L"launch.log"));

 // Backup created for runtime only (excluding mod/)
 assert(ReadText(backupDir / L"module.json") == R"({"version":"4.18.2"})");
 assert(ReadText(backupDir / L"EAI.Launcher.exe") == "old-launcher");
 assert(ReadText(backupDir / L"native" / L"windows-x64" / L"Endfield.Interaction.dll") == "old-dll");
 assert(!fs::exists(backupDir / L"mod"));

 // Incomplete package rejected cleanly
 const fs::path badStage = tempRoot / L"bad-stage";
 WriteText(badStage / L"module.json", R"({"version":"9.9.9"})");
 assert(!ApplyStagedFiles(badStage, targetDir, err));
 assert(!err.empty());
 assert(ReadText(targetDir / L"module.json") == R"({"version":"4.19.0"})");

 fs::remove_all(tempRoot, ec);
}

void TestQuoteCmdArg() {
 using namespace EaiUpdater;
 assert(QuoteCmdArg(L"C:\\Program Files\\EAI") == L"\"C:\\Program Files\\EAI\"");
 assert(QuoteCmdArg(L"a\"b") == L"\"a\\\"b\"");
}
} // namespace

int main() {
 TestVersionComparison();
 TestSessionCookieParsingAndStorage();
 TestParseWorkerFilesResponse();
 TestShouldUpdateRelativePath();
 TestApplyStagedFilesEndToEnd();
 TestQuoteCmdArg();
 std::puts("launcher_updater_tests: ALL PASSED");
 return 0;
}
