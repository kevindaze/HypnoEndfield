#include "custom_audio.h"
#include "audio_decoder.h"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace {

void Check(bool ok, const char* msg) {
 if (!ok) {
  std::cerr << "FAIL: " << msg << "\n";
  std::exit(1);
 }
}

std::vector<uint8_t> MakePcm16Wav(uint32_t sampleRate, uint16_t channels, size_t frames) {
 const uint16_t blockAlign = channels * 2u;
 const uint32_t byteRate = sampleRate * blockAlign;
 const uint32_t dataBytes = static_cast<uint32_t>(frames * blockAlign);
 const uint32_t riffSize = 36u + dataBytes;
 std::vector<uint8_t> out(44u + dataBytes, 0);
 auto putU16 = [&](size_t off, uint16_t v) { std::memcpy(out.data() + off, &v, 2); };
 auto putU32 = [&](size_t off, uint32_t v) { std::memcpy(out.data() + off, &v, 4); };
 std::memcpy(out.data() + 0, "RIFF", 4);
 putU32(4, riffSize);
 std::memcpy(out.data() + 8, "WAVEfmt ", 8);
 putU32(16, 16);
 putU16(20, WAVE_FORMAT_PCM);
 putU16(22, channels);
 putU32(24, sampleRate);
 putU32(28, byteRate);
 putU16(32, blockAlign);
 putU16(34, 16);
 std::memcpy(out.data() + 36, "data", 4);
 putU32(40, dataBytes);
 auto* samples = reinterpret_cast<int16_t*>(out.data() + 44);
 for (size_t i = 0; i < frames * channels; ++i) {
  samples[i] = static_cast<int16_t>(12000.0 * std::sin(double(i) * 0.1));
 }
 return out;
}

std::vector<uint8_t> MakeFloat32Wav(uint32_t sampleRate, uint16_t channels, size_t frames) {
 const uint16_t blockAlign = channels * 4u;
 const uint32_t byteRate = sampleRate * blockAlign;
 const uint32_t dataBytes = static_cast<uint32_t>(frames * blockAlign);
 const uint32_t riffSize = 36u + dataBytes;
 std::vector<uint8_t> out(44u + dataBytes, 0);
 auto putU16 = [&](size_t off, uint16_t v) { std::memcpy(out.data() + off, &v, 2); };
 auto putU32 = [&](size_t off, uint32_t v) { std::memcpy(out.data() + off, &v, 4); };
 std::memcpy(out.data() + 0, "RIFF", 4);
 putU32(4, riffSize);
 std::memcpy(out.data() + 8, "WAVEfmt ", 8);
 putU32(16, 16);
 putU16(20, WAVE_FORMAT_IEEE_FLOAT);
 putU16(22, channels);
 putU32(24, sampleRate);
 putU32(28, byteRate);
 putU16(32, blockAlign);
 putU16(34, 32);
 std::memcpy(out.data() + 36, "data", 4);
 putU32(40, dataBytes);
 auto* samples = reinterpret_cast<float*>(out.data() + 44);
 for (size_t i = 0; i < frames * channels; ++i) {
  samples[i] = 0.5f * std::sin(float(i) * 0.08f);
 }
 return out;
}

void WriteBytes(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
 std::filesystem::create_directories(path.parent_path());
 std::ofstream out(path, std::ios::binary | std::ios::trunc);
 out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
 Check(out.good(), "write temp wav");
}

} // namespace

int main() {
 using namespace CustomAudio;
 const auto tempRoot = std::filesystem::temp_directory_path() / "eai_custom_audio_test";
 std::error_code ec;
 std::filesystem::remove_all(tempRoot, ec);
 const auto userRoot = tempRoot / "user_audio";
 const auto builtinRoot = tempRoot / "builtin_audio";
 const auto srcWavA = tempRoot / "src" / "custom_moan.wav";
 const auto srcWavB = tempRoot / "src" / "oral_climax_48k.wav";
 const auto srcSfx = tempRoot / "src" / "custom_papa.wav";

 WriteBytes(srcWavA, MakePcm16Wav(48000, 1, 1024));
 WriteBytes(srcWavB, MakeFloat32Wav(48000, 2, 1024));
 WriteBytes(srcSfx, MakePcm16Wav(44100, 2, 512));

 // 1. AudioDecoder tests: 48kHz mono PCM16 & 48kHz stereo Float32 WAV.
 {
  AudioDecoder::DecodedPcm dec;
  std::string err;
  Check(AudioDecoder::DecodeFile(srcWavA, dec, true, err), "decode 48k mono wav");
  Check(dec.format.nSamplesPerSec == 48000 && dec.format.nChannels == 1 && dec.format.wBitsPerSample == 16,
        "48k mono format preserved");
  Check(dec.pcmBytes.size() == 1024u * 2u, "48k mono byte count");

  AudioDecoder::DecodedPcm decF;
  Check(AudioDecoder::DecodeFile(srcWavB, decF, false, err), "decode 48k stereo float32 wav");
  Check(decF.format.nSamplesPerSec == 48000 && decF.format.nChannels == 2 && decF.format.wBitsPerSample == 16,
        "float32 converted to 16-bit PCM");
  Check(decF.pcmBytes.size() == 1024u * 4u, "float32 byte count");
 }

 // 2. Builtin defaults & locked packs (including default oral_climax).
 Library lib;
 Check(lib.assets.size() == 11, "11 builtin assets");
 Check(lib.packs.size() == 2, "2 locked default packs (light & deep)");
 Check(lib.packs[0].id == DefaultLightPackId && lib.packs[0].builtin, "light default pack locked");
 Check(lib.packs[1].id == DefaultDeepPackId && lib.packs[1].builtin, "deep default pack locked");
 Check(lib.packs[0].slots[3] == "builtin:light:oral_climax", "light default pack has oral_climax");
 Check(lib.packs[1].slots[3] == "builtin:deep:oral_climax", "deep default pack has oral_climax");
 Check(!lib.RenamePack(DefaultLightPackId, "hack"), "cannot rename locked pack");
 Check(!lib.DeletePack(DefaultLightPackId), "cannot delete locked pack");
 Check(!lib.SetPackSlot(DefaultLightPackId, 0, ""), "cannot edit locked pack slot");
 Check(!lib.RenameAsset("builtin:light:moan", "hack"), "cannot rename builtin asset");
 Check(!lib.DeleteAsset("builtin:light:moan", userRoot), "cannot delete builtin asset");

 // 3. Character default auto-binding & toggle-to-mute.
 Check(lib.ResolvedPackIdForCharacter("chr_chen") == DefaultLightPackId, "unbound character defaults to light pack");
 Check(lib.ResolveVoiceAssetId("chr_chen", 0) == "builtin:light:moan", "default moan resolved");
 Check(lib.ResolveVoiceAssetId("chr_chen", 3) == "builtin:light:oral_climax", "default oral_climax resolved");
 Check(lib.ToggleCharacterPack("chr_chen", DefaultLightPackId), "toggle off default pack");
 Check(lib.ResolvedPackIdForCharacter("chr_chen").empty(), "toggled off character is muted");
 Check(lib.ResolveVoiceAssetId("chr_chen", 0).empty(), "muted character resolves empty voice");
 Check(lib.ToggleCharacterPack("chr_chen", DefaultDeepPackId), "bind deep default pack");
 Check(lib.ResolvedPackIdForCharacter("chr_chen") == DefaultDeepPackId, "deep default pack active");
 Check(lib.ResolveVoiceAssetId("chr_chen", 3) == "builtin:deep:oral_climax", "deep default oral_climax resolved");

 // 3b. Empty pack creation (UI "新增音源套組" flow) starts all slots muted.
 {
  const auto emptyId = lib.CreateEmptyPack("空白測試");
  Check(!emptyId.empty(), "create empty pack");
  const auto* ep = lib.FindPack(emptyId);
  Check(ep && ep->name == "空白測試" && ep->slots[0].empty() && ep->slots[1].empty() && ep->slots[2].empty() && ep->slots[3].empty(),
        "empty pack starts muted on all 4 slots");
  Check(lib.DeletePack(emptyId), "cleanup empty pack");
 }

 // 4. Upload custom assets, toggle staging across categories, create pack.
 std::string err;
 const auto moanId = lib.UploadAsset(Category::Moan, srcWavA, userRoot, err);
 Check(!moanId.empty() && err.empty(), "upload custom moan");
 const auto oralClimaxId = lib.UploadAsset(Category::OralClimax, srcWavB, userRoot, err);
 Check(!oralClimaxId.empty() && err.empty(), "upload custom oral_climax");
 const auto sfxId = lib.UploadAsset(Category::Impact, srcSfx, userRoot, err);
 Check(!sfxId.empty() && err.empty(), "upload custom impact sfx");

 Check(lib.ToggleStagingVoice(0, moanId), "stage moan");
 Check(lib.ToggleStagingVoice(3, oralClimaxId), "stage oral_climax");
 Check(lib.stagingVoiceSlots[0] == moanId && lib.stagingVoiceSlots[3] == oralClimaxId, "staging preserves across categories");
 Check(lib.ToggleStagingVoice(0, moanId) && lib.stagingVoiceSlots[0].empty(), "toggle radio deselects");
 Check(lib.ToggleStagingVoice(0, moanId), "reselect moan");

 const auto packA = lib.CreatePackFromStaging("專屬套組A");
 const auto packB = lib.CreatePackFromStaging("");
 Check(!packA.empty() && !packB.empty(), "created two custom packs");
 Check(lib.FindPack(packB)->name == "自訂套組 1", "blank name auto-numbered");
 Check(lib.RenameAsset(moanId, "小陳叫床"), "rename custom asset");
 Check(lib.FindAsset(moanId)->name == "小陳叫床", "asset name updated");

 // Bind packA to chr_perlica and verify oral_climax resolves.
 Check(lib.ToggleCharacterPack("chr_perlica", packA), "bind packA to chr_perlica");
 Check(lib.ResolveVoiceAssetId("chr_perlica", 0) == moanId, "packA moan resolved");
 Check(lib.ResolveVoiceAssetId("chr_perlica", 1).empty(), "packA empty climax is muted");
 Check(lib.ResolveVoiceAssetId("chr_perlica", 3) == oralClimaxId, "packA oral_climax resolved");

 // 5. Pack slot clear only clears binding, does not delete original file.
 const auto oralPath = lib.ResolveAssetPath(oralClimaxId, builtinRoot, userRoot);
 Check(std::filesystem::is_regular_file(oralPath), "uploaded file exists on disk");
 Check(lib.SetPackSlot(packB, 3, ""), "clear packB oral_climax slot");
 Check(lib.FindPack(packB)->slots[3].empty(), "packB slot cleared");
 Check(lib.FindAsset(oralClimaxId) != nullptr && std::filesystem::is_regular_file(oralPath),
       "clearing pack slot keeps original audio file");

 // 6. Delete original asset: reference check & cascade clear.
 const auto refs = lib.FindReferencingPackNames(moanId);
 Check(refs.size() == 2 && refs[0] == "專屬套組A" && refs[1] == "自訂套組 1", "referencing packs reported");
 const auto moanPath = lib.ResolveAssetPath(moanId, builtinRoot, userRoot);
 Check(lib.DeleteAsset(moanId, userRoot), "delete referenced custom asset");
 Check(!std::filesystem::exists(moanPath), "deleted asset file removed from disk");
 Check(lib.FindPack(packA)->slots[0].empty() && lib.FindPack(packB)->slots[0].empty(),
       "deleted asset cleared from all referencing packs");
 Check(lib.stagingVoiceSlots[0].empty(), "deleted asset cleared from staging");

 // 7. Global SFX toggle radio & mute.
 Check(lib.ResolveSfxAssetId(1) == "builtin:sfx:impact", "default impact sfx active");
 Check(lib.ToggleActiveSfx(1, sfxId) && lib.ResolveSfxAssetId(1) == sfxId, "switch to custom sfx");
 Check(lib.ToggleActiveSfx(1, sfxId) && lib.ResolveSfxAssetId(1).empty(), "toggle off sfx -> mute");

 // 8. Delete pack sets bound characters to muted.
 Check(lib.DeletePack(packA), "delete packA");
 Check(lib.ResolvedPackIdForCharacter("chr_perlica").empty(), "deleted bound pack mutes character");

 // 9. Save / Load roundtrip persistence.
 const auto jsonPath = tempRoot / "custom-audio.json";
 Check(lib.Save(jsonPath), "save custom-audio.json");
 Library reloaded;
 Check(reloaded.Load(jsonPath, userRoot), "load custom-audio.json");
 Check(reloaded.FindAsset(oralClimaxId) != nullptr, "reloaded custom oral_climax");
 Check(reloaded.FindAsset(sfxId) != nullptr, "reloaded custom sfx");
 Check(reloaded.FindPack(packB) != nullptr, "reloaded custom packB");
 Check(reloaded.ResolvedPackIdForCharacter("chr_chen") == DefaultDeepPackId, "reloaded character binding");
 Check(reloaded.ResolvedPackIdForCharacter("chr_perlica").empty(), "reloaded muted character state");
 Check(reloaded.ResolveSfxAssetId(1).empty(), "reloaded muted sfx state");

 std::filesystem::remove_all(tempRoot, ec);
 std::cout << "CustomAudio & AudioDecoder tests passed.\n";
 return 0;
}
