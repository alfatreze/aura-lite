#include "common.h"
#include "LoaderCaps.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_resolve_save.h"
#pragma push_macro("snprintf")
#undef snprintf
#include "aura/profiles.hpp"
#pragma pop_macro("snprintf")
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"

#if !defined(__NDS__)
#include "host_fs.h"
#endif

#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    constexpr const char* kLaunchStatePath = "/_aura/state/launch.json";
    constexpr const char* kOwnerPlaytimePath = "/_aura/playtime.txt";
    constexpr const char* kNdsBootstrapGlobalIni = "/_nds/nds-bootstrap.ini";
    constexpr const char* kNdsBootstrapBackupIni = "/_aura/backups/nds-bootstrap.ini.bak";
    constexpr const char* kNdsBootstrapTxJson = "/_aura/state/nds-bootstrap.tx.json";

    class Sha256
    {
    public:
        Sha256() { Init(); }

        void Init()
        {
            _state[0] = 0x6a09e667u;
            _state[1] = 0xbb67ae85u;
            _state[2] = 0x3c6ef372u;
            _state[3] = 0xa54ff53au;
            _state[4] = 0x510e527fu;
            _state[5] = 0x9b05688cu;
            _state[6] = 0x1f83d9abu;
            _state[7] = 0x5be0cd19u;
            _bitLen = 0;
            _bufLen = 0;
        }

        void Update(const void* data, size_t len)
        {
            const u8* p = static_cast<const u8*>(data);
            for (size_t i = 0; i < len; ++i)
            {
                _buf[_bufLen++] = p[i];
                if (_bufLen == 64)
                {
                    Transform(_buf);
                    _bitLen += 512ULL;
                    _bufLen = 0;
                }
            }
        }

        std::array<u8, 32> Final()
        {
            size_t idx = _bufLen;
            const u64 totalBits = _bitLen + static_cast<u64>(_bufLen) * 8ULL;
            if (_bufLen < 56)
            {
                _buf[idx++] = 0x80;
                while (idx < 56) _buf[idx++] = 0x00;
            }
            else
            {
                _buf[idx++] = 0x80;
                while (idx < 64) _buf[idx++] = 0x00;
                Transform(_buf);
                memset(_buf, 0, 56);
            }
            for (int i = 0; i < 8; ++i)
                _buf[56 + i] = static_cast<u8>((totalBits >> ((7 - i) * 8)) & 0xFFu);
            Transform(_buf);
            std::array<u8, 32> out{};
            for (size_t i = 0; i < 8; ++i)
            {
                out[i * 4 + 0] = static_cast<u8>((_state[i] >> 24) & 0xFFu);
                out[i * 4 + 1] = static_cast<u8>((_state[i] >> 16) & 0xFFu);
                out[i * 4 + 2] = static_cast<u8>((_state[i] >> 8) & 0xFFu);
                out[i * 4 + 3] = static_cast<u8>(_state[i] & 0xFFu);
            }
            return out;
        }

    private:
        u32 _state[8]{};
        u64 _bitLen = 0;
        u8 _buf[64]{};
        size_t _bufLen = 0;

        static constexpr u32 RotR(u32 v, u32 b) { return (v >> b) | (v << (32 - b)); }

        void Transform(const u8 block[64])
        {
            static constexpr u32 kK[64] = {
                0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
                0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
                0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
                0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
                0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
                0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
                0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
                0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
            };
            u32 m[64]{};
            for (int i = 0; i < 16; ++i)
            {
                m[i] = (static_cast<u32>(block[i * 4]) << 24) |
                       (static_cast<u32>(block[i * 4 + 1]) << 16) |
                       (static_cast<u32>(block[i * 4 + 2]) << 8) |
                       static_cast<u32>(block[i * 4 + 3]);
            }
            for (int i = 16; i < 64; ++i)
            {
                const u32 s0 = RotR(m[i - 15], 7) ^ RotR(m[i - 15], 18) ^ (m[i - 15] >> 3);
                const u32 s1 = RotR(m[i - 2], 17) ^ RotR(m[i - 2], 19) ^ (m[i - 2] >> 10);
                m[i] = m[i - 16] + s0 + m[i - 7] + s1;
            }
            u32 a = _state[0], b = _state[1], c = _state[2], d = _state[3];
            u32 e = _state[4], f = _state[5], g = _state[6], h = _state[7];
            for (int i = 0; i < 64; ++i)
            {
                const u32 S1 = RotR(e, 6) ^ RotR(e, 11) ^ RotR(e, 25);
                const u32 ch = (e & f) ^ ((~e) & g);
                const u32 t1 = h + S1 + ch + kK[i] + m[i];
                const u32 S0 = RotR(a, 2) ^ RotR(a, 13) ^ RotR(a, 22);
                const u32 maj = (a & b) ^ (a & c) ^ (b & c);
                const u32 t2 = S0 + maj;
                h = g; g = f; f = e; e = d + t1;
                d = c; c = b; b = a; a = t1 + t2;
            }
            _state[0] += a; _state[1] += b; _state[2] += c; _state[3] += d;
            _state[4] += e; _state[5] += f; _state[6] += g; _state[7] += h;
        }
    };

    struct NdsBootstrapTxRecord
    {
        u32 schemaVersion = 1;
        std::string txId;
        bool originalExisted = false;
        std::string originalSha256;
        std::string stagedSha256;
    };

    std::string toLowerHex64OrEmpty(std::string_view sv)
    {
        std::string out(sv);
        for (char& c : out)
        {
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c + ('a' - 'A'));
        }
        return out;
    }

    bool isCanonicalHex64(std::string_view sv)
    {
        if (sv.size() != 64)
            return false;
        for (char c : sv)
        {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                return false;
        }
        return true;
    }

    std::string digestToHex(const std::array<u8, 32>& digest)
    {
        static constexpr char kHex[] = "0123456789abcdef";
        std::string out;
        out.reserve(64);
        for (u8 b : digest)
        {
            out.push_back(kHex[(b >> 4) & 0xFu]);
            out.push_back(kHex[b & 0xFu]);
        }
        return out;
    }

    std::string computeBufferSha256Hex(const void* data, size_t len)
    {
        Sha256 sha;
        if (data && len > 0)
            sha.Update(data, len);
        return digestToHex(sha.Final());
    }

    bool parseNdsBootstrapTxJson(std::string_view json, NdsBootstrapTxRecord& out)
    {
        size_t pos = aura::detail::SkipWs(json, 0);
        if (pos >= json.size() || json[pos] != '{')
            return false;
        ++pos;
        NdsBootstrapTxRecord tx;
        tx.schemaVersion = 0;
        bool sawOrigExisted = false;
        bool sawClose = false;
        while (pos < json.size())
        {
            pos = aura::detail::SkipWs(json, pos);
            if (pos >= json.size())
                return false;
            if (json[pos] == '}')
            {
                ++pos;
                sawClose = true;
                break;
            }
            if (json[pos] == ',')
            {
                ++pos;
                continue;
            }
            const size_t before = pos;
            std::string key;
            if (!aura::detail::ParseJsonString(json, pos, key))
                return false;
            pos = aura::detail::SkipWs(json, pos);
            if (pos >= json.size() || json[pos] != ':')
                return false;
            ++pos;
            pos = aura::detail::SkipWs(json, pos);
            if (key == "schemaVersion")
            {
                int iv = -1;
                if (!aura::detail::ParseJsonInt(json, pos, iv) || iv < 0)
                    return false;
                tx.schemaVersion = static_cast<u32>(iv);
            }
            else if (key == "originalExisted")
            {
                if (json.substr(pos, 4) == "true")
                {
                    tx.originalExisted = true;
                    pos += 4;
                }
                else if (json.substr(pos, 5) == "false")
                {
                    tx.originalExisted = false;
                    pos += 5;
                }
                else
                {
                    return false;
                }
                sawOrigExisted = true;
            }
            else if (pos < json.size() && json[pos] == '"')
            {
                std::string sv;
                if (!aura::detail::ParseJsonString(json, pos, sv))
                    return false;
                if (key == "txId") tx.txId = sv;
                else if (key == "originalSha256") tx.originalSha256 = toLowerHex64OrEmpty(sv);
                else if (key == "stagedSha256") tx.stagedSha256 = toLowerHex64OrEmpty(sv);
            }
            else
            {
                return false;
            }
            if (pos <= before)
                return false;
        }
        if (!sawClose)
            return false;
        pos = aura::detail::SkipWs(json, pos);
        if (pos != json.size())
            return false;
        if (tx.schemaVersion != 1 || !sawOrigExisted || tx.txId.empty())
            return false;
        if (tx.originalExisted && !isCanonicalHex64(tx.originalSha256))
            return false;
        if (!tx.originalExisted && !tx.originalSha256.empty())
            return false;
        if (!isCanonicalHex64(tx.stagedSha256))
            return false;
        out = std::move(tx);
        return true;
    }

    void ensureDirIfMissing(const char* dir)
    {
        FILINFO st{};
        if (f_stat(dir, &st) != FR_OK)
            f_mkdir(dir);
    }

    bool isRegularFatFile(const char* path)
    {
        if (!path || path[0] == '\0')
            return false;
        FILINFO st{};
        return f_stat(path, &st) == FR_OK && (st.fattrib & AM_DIR) == 0;
    }

    bool hasAnyFileOrSidecar(const char* basePath)
    {
        std::string part = std::string(basePath) + ".part";
        std::string bak = std::string(basePath) + ".bak";
        return isRegularFatFile(basePath) || isRegularFatFile(part.c_str()) || isRegularFatFile(bak.c_str());
    }

    bool computeFatFileSha256Hex(const char* path, std::string& outHex)
    {
        outHex.clear();
        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;
        const u32 totalSize = static_cast<u32>(f.GetSize());
        Sha256 sha;
        u8 buf[1024]{};
        u32 remaining = totalSize;
        while (remaining > 0)
        {
            const u32 want = (remaining < sizeof(buf)) ? remaining : static_cast<u32>(sizeof(buf));
            u32 got = 0;
            if (f.Read(buf, want, got) != FR_OK || got != want)
            {
                f.Close();
                return false;
            }
            sha.Update(buf, got);
            remaining -= got;
        }
        if (f.Close() != FR_OK)
            return false;

        outHex = digestToHex(sha.Final());
        return true;
    }

    bool validateFatNonEmptyFile(const char* path, void*)
    {
        FILINFO st{};
        return isRegularFatFile(path) && f_stat(path, &st) == FR_OK && st.fsize > 0;
    }

    bool validateFatFileSha256(const char* path, void* ctx)
    {
        const auto* expected = static_cast<const std::string*>(ctx);
        if (!expected)
            return false;
        std::string actual;
        return computeFatFileSha256Hex(path, actual) && actual == *expected;
    }

    bool validateNdsBootstrapTxFatFile(const char* path, void*)
    {
        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;
        const u32 sz = static_cast<u32>(f.GetSize());
        if (sz == 0 || sz >= 2048)
            return false;
        std::string raw(sz, '\0');
        u32 bytesRead = 0;
        if (f.Read(raw.data(), sz, bytesRead) != FR_OK || bytesRead != sz)
            return false;
        if (f.Close() != FR_OK)
            return false;
        NdsBootstrapTxRecord parsed{};
        return parseNdsBootstrapTxJson(raw, parsed);
    }

#if defined(__NDS__)
    bool validateLaunchStateFile(const char* path, void*)
    {
        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;
        u32 sz = static_cast<u32>(f.GetSize());
        if (sz == 0 || sz >= 1024)
            return false;
        char buf[1024]{};
        u32 bytesRead = 0;
        if (f.Read(buf, sz, bytesRead) != FR_OK || bytesRead != sz)
            return false;
        if (f.Close() != FR_OK)
            return false;
        buf[bytesRead < sizeof(buf) ? bytesRead : (sizeof(buf) - 1)] = '\0';
        AuraLaunchState parsed{};
        return aura_parse_launch_state_json(buf, &parsed);
    }
#endif

    bool isOwnerProfileUid(const char* uid8)
    {
        if (!uid8 || uid8[0] == '\0')
            return true;
        return strcasecmp(uid8, "owner001") == 0 || strcasecmp(uid8, "owner") == 0;
    }

    void buildProfilePlaytimePath(const char* uid8, char* outPath, size_t outSize)
    {
        if (isOwnerProfileUid(uid8))
        {
            StringUtil::Copy(outPath, kOwnerPlaytimePath, static_cast<u32>(outSize));
            return;
        }
        char cleanUid[9]{};
        aura_sanitize_uid8(uid8, cleanUid);
        mini_snprintf(outPath, outSize, "/_aura/p/%s/playtime.txt", cleanUid);
    }

    bool recordPlaytimeToPath(const char* playtimePath, const char* gameCode, u32 durationMinutes)
    {
        if (!playtimePath || !gameCode || gameCode[0] == '\0')
            return false;

        struct Entry
        {
            std::string code;
            u32 minutes;
        };
        std::vector<Entry> rows;

        {
            File f;
            if (f.Open(playtimePath, FA_READ | FA_OPEN_EXISTING) == FR_OK)
            {
                u32 sz = f.GetSize();
                if (sz > 0 && sz < 32 * 1024)
                {
                    std::string text(sz, '\0');
                    if (f.ReadExact(text.data(), sz))
                    {
                        size_t pos = 0;
                        while (pos < text.size())
                        {
                            size_t end = text.find('\n', pos);
                            if (end == std::string::npos) end = text.size();
                            std::string line = text.substr(pos, end - pos);
                            if (!line.empty() && line.back() == '\r') line.pop_back();
                            size_t eq = line.find('=');
                            if (eq != std::string::npos && eq > 0)
                            {
                                rows.push_back(Entry {
                                    line.substr(0, eq),
                                    static_cast<u32>(strtoul(line.substr(eq + 1).c_str(), nullptr, 10))
                                });
                            }
                            pos = end + 1;
                        }
                    }
                }
            }
        }

        bool updated = false;
        for (auto& r : rows)
        {
            if (r.code == gameCode)
            {
                r.minutes += durationMinutes;
                updated = true;
                break;
            }
        }
        if (!updated)
        {
            rows.push_back(Entry { gameCode, durationMinutes });
        }

        std::string out;
        for (const auto& r : rows)
        {
            char lineBuf[96]{};
            int n = mini_snprintf(lineBuf, sizeof(lineBuf), "%s=%lu\n", r.code.c_str(), static_cast<unsigned long>(r.minutes));
            if (n > 0) out.append(lineBuf, static_cast<size_t>(n));
        }

        return AtomicFatFile::WriteValidated(playtimePath, out.data(), static_cast<u32>(out.size()));
    }

    u32 loadPlaytimeFromPath(const char* playtimePath, const char* gameCode)
    {
        if (!playtimePath || !gameCode || gameCode[0] == '\0')
            return 0;

        File f;
        if (f.Open(playtimePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return 0;

        u32 sz = f.GetSize();
        if (sz == 0 || sz >= 32 * 1024)
            return 0;

        std::string text(sz, '\0');
        if (!f.ReadExact(text.data(), sz))
            return 0;

        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t eq = line.find('=');
            if (eq != std::string::npos && line.substr(0, eq) == gameCode)
            {
                return static_cast<u32>(strtoul(line.substr(eq + 1).c_str(), nullptr, 10));
            }
            pos = end + 1;
        }
        return 0;
    }
}

LoaderCapabilities DetectLoaderCaps(bool isDsiSdMode, bool hasPicoLoaderBins, bool hasNdsBootstrapNds)
{
    if (isDsiSdMode && hasNdsBootstrapNds)
    {
        return LoaderCapabilities {
            LoaderBackend::NdsBootstrap3dsSd,
            true,
            true,
            true,
            true,
            "nds-bootstrap (3DS/DSi SD)"
        };
    }
    if (hasPicoLoaderBins || !hasNdsBootstrapNds)
    {
        return LoaderCapabilities {
            LoaderBackend::PicoLoader,
            true,
            true,
            true,
            false,
            "Pico-Loader"
        };
    }
    return LoaderCapabilities {
        LoaderBackend::NdsBootstrap3dsSd,
        true,
        true,
        true,
        true,
        "nds-bootstrap"
    };
}

bool PrepareNdsBootstrapLaunchSafe(const char* romPath, const char* savePath, bool widescreen)
{
    if (!romPath || romPath[0] == 0)
        return false;

    ensureDirIfMissing("/_aura");
    ensureDirIfMissing("/_aura/backups");
    ensureDirIfMissing("/_aura/saves");
    ensureDirIfMissing("/_aura/state");
    ensureDirIfMissing("/_nds");

    if (hasAnyFileOrSidecar(kNdsBootstrapTxJson))
    {
        if (RestoreNdsBootstrapIniTx() == NdsBootstrapRestoreStatus::FailedPreserveEvidence)
            return false;
    }

    char iniBuf[768]{};
    int len = mini_snprintf(
        iniBuf,
        sizeof(iniBuf),
        "[NDS-BOOTSTRAP]\n"
        "NDS_PATH = %s\n"
        "SAV_PATH = %s\n"
        "LANGUAGE = -1\n"
        "DSI_MODE = 0\n"
        "BOOST_CPU = 1\n"
        "BOOST_VRAM = 1\n"
        "WIDESCREEN = %d\n",
        romPath,
        (savePath && savePath[0]) ? savePath : "/_aura/saves/default.sav",
        widescreen ? 1 : 0);
    if (len <= 0 || len >= static_cast<int>(sizeof(iniBuf)))
        return false;

    NdsBootstrapTxRecord tx;
    tx.schemaVersion = 1;
    tx.txId = "aura-lite-ndsbs";
    tx.stagedSha256 = computeBufferSha256Hex(iniBuf, static_cast<size_t>(len));

    if (isRegularFatFile(kNdsBootstrapGlobalIni))
    {
        if (!computeFatFileSha256Hex(kNdsBootstrapGlobalIni, tx.originalSha256))
            return false;
        tx.originalExisted = true;
        if (!AtomicFatFile::CopyAndVerify(kNdsBootstrapGlobalIni, kNdsBootstrapBackupIni))
            return false;
        std::string bakSha;
        if (!computeFatFileSha256Hex(kNdsBootstrapBackupIni, bakSha) || bakSha != tx.originalSha256)
            return false;
    }
    else
    {
        tx.originalExisted = false;
        f_unlink(kNdsBootstrapBackupIni);
    }

    char txJsonBuf[512]{};
    int txLen = mini_snprintf(
        txJsonBuf,
        sizeof(txJsonBuf),
        "{\n"
        "  \"schemaVersion\": 1,\n"
        "  \"txId\": \"%s\",\n"
        "  \"originalExisted\": %s,\n"
        "  \"originalSha256\": \"%s\",\n"
        "  \"stagedSha256\": \"%s\"\n"
        "}\n",
        tx.txId.c_str(),
        tx.originalExisted ? "true" : "false",
        tx.originalSha256.c_str(),
        tx.stagedSha256.c_str());
    if (txLen <= 0 || txLen >= static_cast<int>(sizeof(txJsonBuf)))
        return false;

    if (!AtomicFatFile::WriteValidated(
            kNdsBootstrapTxJson,
            txJsonBuf,
            static_cast<u32>(txLen),
            validateNdsBootstrapTxFatFile,
            nullptr))
    {
        return false;
    }

    return AtomicFatFile::WriteValidated(
        kNdsBootstrapGlobalIni,
        iniBuf,
        static_cast<u32>(len),
        validateFatFileSha256,
        &tx.stagedSha256);
}

NdsBootstrapRestoreStatus RestoreNdsBootstrapIniTx()
{
    AtomicFatFile::RecoverValidated(kNdsBootstrapGlobalIni, validateFatNonEmptyFile, nullptr);
    AtomicFatFile::RecoverValidated(kNdsBootstrapBackupIni, validateFatNonEmptyFile, nullptr);

    if (!hasAnyFileOrSidecar(kNdsBootstrapTxJson))
        return NdsBootstrapRestoreStatus::Clean;

    if (!AtomicFatFile::RecoverValidated(kNdsBootstrapTxJson, validateNdsBootstrapTxFatFile, nullptr))
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;

    File f;
    if (f.Open(kNdsBootstrapTxJson, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    const u32 sz = static_cast<u32>(f.GetSize());
    if (sz == 0 || sz >= 2048)
    {
        f.Close();
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    }
    std::string raw(sz, '\0');
    u32 bytesRead = 0;
    const bool readOk = (f.Read(raw.data(), sz, bytesRead) == FR_OK && bytesRead == sz);
    f.Close();
    if (!readOk)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;

    NdsBootstrapTxRecord tx{};
    if (!parseNdsBootstrapTxJson(raw, tx))
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;

    std::string liveSha;
    const bool liveExists = isRegularFatFile(kNdsBootstrapGlobalIni);
    if (liveExists && computeFatFileSha256Hex(kNdsBootstrapGlobalIni, liveSha))
    {
        if (liveSha != tx.stagedSha256)
        {
            f_unlink(kNdsBootstrapBackupIni);
            f_unlink(kNdsBootstrapTxJson);
            return NdsBootstrapRestoreStatus::SkippedExternalModification;
        }
    }

    if (tx.originalExisted)
    {
        std::string bakSha;
        if (!computeFatFileSha256Hex(kNdsBootstrapBackupIni, bakSha) || bakSha != tx.originalSha256)
            return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
        if (!AtomicFatFile::CopyAndVerify(kNdsBootstrapBackupIni, kNdsBootstrapGlobalIni))
            return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
        std::string restoredSha;
        if (!computeFatFileSha256Hex(kNdsBootstrapGlobalIni, restoredSha) || restoredSha != tx.originalSha256)
            return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
        f_unlink(kNdsBootstrapBackupIni);
        f_unlink(kNdsBootstrapTxJson);
        return NdsBootstrapRestoreStatus::RestoredOriginal;
    }

    if (liveExists)
    {
        f_unlink(kNdsBootstrapGlobalIni);
    }
    f_unlink(kNdsBootstrapBackupIni);
    f_unlink(kNdsBootstrapTxJson);
    return NdsBootstrapRestoreStatus::RemovedStagedOriginalAbsent;
}

bool RecordRasalopaPlaytimeSession(const char* gameCode, u32 durationMinutes)
{
    return recordPlaytimeToPath(kOwnerPlaytimePath, gameCode, durationMinutes);
}

u32 LoadRasalopaPlaytimeTotal(const char* gameCode)
{
    return loadPlaytimeFromPath(kOwnerPlaytimePath, gameCode);
}

bool RecordRasalopaPlaytimeSessionForProfile(const char* uid8, const char* gameCode, u32 durationMinutes)
{
    char path[128]{};
    buildProfilePlaytimePath(uid8, path, sizeof(path));
    return recordPlaytimeToPath(path, gameCode, durationMinutes);
}

u32 LoadRasalopaPlaytimeTotalForProfile(const char* uid8, const char* gameCode)
{
    char path[128]{};
    buildProfilePlaytimePath(uid8, path, sizeof(path));
    return loadPlaytimeFromPath(path, gameCode);
}

bool SaveAuraLaunchStateAtomic(const AuraLaunchState& state)
{
    AtomicFatFile::EnsureParentDirectories(kLaunchStatePath);
#if !defined(__NDS__)
    std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
    return aura_save_launch_state_atomic(hostPath.c_str(), &state);
#else
    char jsonBuf[1024]{};
    if (!aura_serialize_launch_state_json(&state, jsonBuf, sizeof(jsonBuf)))
        return false;
    return AtomicFatFile::WriteValidated(
        kLaunchStatePath,
        jsonBuf,
        static_cast<u32>(strlen(jsonBuf)),
        validateLaunchStateFile,
        nullptr);
#endif
}

bool LoadAndConsumeAuraLaunchState(AuraLaunchState& outState)
{
#if !defined(__NDS__)
    std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
    return aura_load_and_consume_launch_state(hostPath.c_str(), &outState);
#else
    memset(&outState, 0, sizeof(outState));
    AtomicFatFile::RecoverValidated(kLaunchStatePath, validateLaunchStateFile, nullptr);

    File f;
    if (f.Open(kLaunchStatePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;
    u32 sz = f.GetSize();
    if (sz == 0 || sz >= 1024)
    {
        f.Close();
        f_unlink(kLaunchStatePath);
        return false;
    }
    char buf[1024]{};
    u32 bytesRead = 0;
    const bool readOk = (f.Read(buf, sz, bytesRead) == FR_OK && bytesRead > 0);
    f.Close();
    f_unlink(kLaunchStatePath);
    if (!readOk)
        return false;
    buf[bytesRead < sizeof(buf) ? bytesRead : (sizeof(buf) - 1)] = '\0';
    return aura_parse_launch_state_json(buf, &outState);
#endif
}

bool ConsumeLaunchStateAndCreditPlaytime(u32 playFrames, AuraLaunchState* outConsumedState)
{
    AuraLaunchState st{};
    if (!LoadAndConsumeAuraLaunchState(st))
        return false;

    if (outConsumedState)
        *outConsumedState = st;

    if (!st.valid || playFrames == 0 || st.gameCode[0] == '\0')
        return true;

    u32 minutes = playFrames / 3600u;
    if (minutes == 0)
        minutes = 1u;

    return RecordRasalopaPlaytimeSessionForProfile(st.uid8, st.gameCode, minutes);
}

bool ProcessBootPlaytimeReturn(int argc, const char* const* argv, AuraLaunchState* outConsumedState)
{
    uint32_t frames = 0;
    const bool hasFrames = aura_parse_playframes_arg(argc, argv, &frames);
    return ConsumeLaunchStateAndCreditPlaytime(hasFrames ? frames : 0u, outConsumedState);
}

bool PreparePicoLoaderNdsLaunch(
    const char* uid8,
    bool isOwner,
    const char* romPath,
    const char* gameCode4,
    const char* ownerSlotSaveOverride,
    u16 quickReturnMask,
    u16 igmMask,
    u16 rtsMask,
    char* outSavePath,
    size_t outSavePathSize,
    char* outError,
    size_t outErrorSize,
    u8 saveSlot)
{
    if (!romPath || romPath[0] == '\0' || !outSavePath || outSavePathSize == 0)
    {
        if (outError && outErrorSize > 0)
            mini_snprintf(outError, outErrorSize, "Invalid launch parameters");
        return false;
    }

    if (!aura_validate_hotkey_set(quickReturnMask, igmMask, rtsMask, outError, outErrorSize))
        return false;

    if (saveSlot > 0 && saveSlot <= 3)
    {
        if (!aura_resolve_ds_slot_save_path(isOwner, uid8, gameCode4, romPath, saveSlot, outSavePath, outSavePathSize))
        {
            if (outError && outErrorSize > 0)
                mini_snprintf(outError, outErrorSize, "Failed to resolve slot save path");
            return false;
        }
    }
    else
    {
        if (!aura_resolve_save(isOwner, uid8, gameCode4, romPath, outSavePath, outSavePathSize))
        {
            if (outError && outErrorSize > 0)
                mini_snprintf(outError, outErrorSize, "Failed to resolve save path");
            return false;
        }

        if (isOwner && ownerSlotSaveOverride && ownerSlotSaveOverride[0] != '\0')
        {
            StringUtil::Copy(outSavePath, ownerSlotSaveOverride, static_cast<u32>(outSavePathSize));
        }
    }

    if (!isOwner && outSavePath[0] != '\0')
    {
        AtomicFatFile::EnsureParentDirectories(outSavePath);
    }

    AuraLaunchState state{};
    if (isOwner && (!uid8 || uid8[0] == '\0'))
        StringUtil::Copy(state.uid8, "owner001", sizeof(state.uid8));
    else
        aura_sanitize_uid8(uid8, state.uid8);

    StringUtil::Copy(state.romPath, romPath, sizeof(state.romPath));
    aura_sanitize_gamecode4(gameCode4, state.gameCode);
    StringUtil::Copy(state.savePath, outSavePath, sizeof(state.savePath));
    StringUtil::Copy(state.loaderId, "rasalopa", sizeof(state.loaderId));
    state.launchedAtUtc = 0;
    state.valid = true;

    if (!SaveAuraLaunchStateAtomic(state))
    {
        if (outError && outErrorSize > 0)
            mini_snprintf(outError, outErrorSize, "Failed to persist launch state");
        return false;
    }

    if (outError && outErrorSize > 0)
        outError[0] = '\0';
    return true;
}
