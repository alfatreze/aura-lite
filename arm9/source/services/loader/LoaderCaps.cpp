#include "common.h"
#include "LoaderCaps.h"
#include "ProfileActivity.h"
#include "json/ArduinoJson.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_resolve_save.h"
#pragma push_macro("snprintf")
#undef snprintf
#include "aura/profiles.hpp"
#include "aura/profile_state_format.hpp"
#pragma pop_macro("snprintf")
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"

#if !defined(__NDS__)
#include "host_fs.h"
#endif

#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <string_view>
#include <time.h>
#include <vector>

namespace
{
    constexpr const char* kLaunchStatePath = "/_aura/state/launch.json";
    constexpr const char* kOwnerPlaytimeLegacyTxtPath = "/_aura/playtime.txt";
    constexpr const char* kPicoPlaytimeLegacyTxtPath = "/_pico/playtime.txt";
    constexpr u32 kMaxPlaytimeFileBytes = 256u * 1024u;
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
        return AtomicFatFile::ProbeFile(path) == AtomicFatFile::FatProbeStatus::Regular;
    }

    bool hasAnyFileOrSidecar(const char* basePath)
    {
        std::string part = std::string(basePath) + ".part";
        std::string bak = std::string(basePath) + ".bak";
        return AtomicFatFile::ProbeFile(basePath) != AtomicFatFile::FatProbeStatus::Absent ||
               AtomicFatFile::ProbeFile(part.c_str()) != AtomicFatFile::FatProbeStatus::Absent ||
               AtomicFatFile::ProbeFile(bak.c_str()) != AtomicFatFile::FatProbeStatus::Absent;
    }

#if !defined(__NDS__)
    bool matchesFaultFilter(const char* path, const char* substr)
    {
        return path && substr && substr[0] != '\0' && strstr(path, substr) != nullptr;
    }
#endif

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

    struct LaunchValidateCtx
    {
        bool sawIoError = false;
        bool sawCorrupt = false;
    };

    bool validateLaunchStateFile(const char* path, void* ctxPtr)
    {
        auto* ctx = static_cast<LaunchValidateCtx*>(ctxPtr);
        File f;
        const FRESULT frOpen = f.Open(path, FA_READ | FA_OPEN_EXISTING);
        if (frOpen != FR_OK)
        {
            if (ctx && frOpen != FR_NO_FILE && frOpen != FR_NO_PATH)
                ctx->sawIoError = true;
            return false;
        }
        u32 sz = static_cast<u32>(f.GetSize());
        if (sz == 0 || sz >= 1024)
        {
            f.Close();
            if (ctx) ctx->sawCorrupt = true;
            return false;
        }
        char buf[1024]{};
        u32 bytesRead = 0;
        const FRESULT frRead = f.Read(buf, sz, bytesRead);
        const FRESULT frClose = f.Close();
        if (frRead != FR_OK || bytesRead != sz || frClose != FR_OK)
        {
            if (ctx) ctx->sawIoError = true;
            return false;
        }
        buf[bytesRead < sizeof(buf) ? bytesRead : (sizeof(buf) - 1)] = '\0';
        AuraLaunchState parsed{};
        if (!aura_parse_launch_state_json(buf, &parsed))
        {
            if (ctx) ctx->sawCorrupt = true;
            return false;
        }
        return true;
    }

    bool quarantineCorruptLaunchState()
    {
        ensureDirIfMissing("/_aura");
        ensureDirIfMissing(aura::ProfilePaths::QuarantineDir());

        char qPath[256]{};
        bool allocated = false;
        for (u32 idx = 1; idx < 10000u; ++idx)
        {
            const int n = mini_snprintf(
                qPath, sizeof(qPath),
                "%s/launch_corrupt_%u.json",
                aura::ProfilePaths::QuarantineDir(),
                static_cast<unsigned>(idx));
            if (n <= 0 || static_cast<size_t>(n) >= sizeof(qPath))
                return false;
            const AtomicFatFile::FatProbeStatus qp = AtomicFatFile::ProbeFile(qPath);
            if (qp == AtomicFatFile::FatProbeStatus::Error)
                return false;
            if (qp == AtomicFatFile::FatProbeStatus::Absent)
            {
                allocated = true;
                break;
            }
        }
        if (!allocated)
            return false;

        const AtomicFatFile::FatProbeStatus mainProbe = AtomicFatFile::ProbeFile(kLaunchStatePath);
        if (mainProbe == AtomicFatFile::FatProbeStatus::Error)
            return false;
        if (mainProbe == AtomicFatFile::FatProbeStatus::Regular)
        {
            if (!AtomicFatFile::CopyAndVerify(kLaunchStatePath, qPath))
                return false;
            if (f_unlink(kLaunchStatePath) != FR_OK)
                return false;
        }

        const std::string partPath = std::string(kLaunchStatePath) + ".part";
        const std::string bakPath = std::string(kLaunchStatePath) + ".bak";
        const AtomicFatFile::FatProbeStatus partProbe = AtomicFatFile::ProbeFile(partPath.c_str());
        const AtomicFatFile::FatProbeStatus bakProbe = AtomicFatFile::ProbeFile(bakPath.c_str());
        if (partProbe == AtomicFatFile::FatProbeStatus::Error ||
            bakProbe == AtomicFatFile::FatProbeStatus::Error)
        {
            return false;
        }
        if (partProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(partPath.c_str()) != FR_OK)
            return false;
        if (bakProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(bakPath.c_str()) != FR_OK)
            return false;

        return true;
    }

    bool isOwnerProfileUid(const char* uid8)
    {
        if (!uid8 || uid8[0] == '\0')
            return true;
        return strcasecmp(uid8, "owner001") == 0 || strcasecmp(uid8, "owner") == 0;
    }

    std::string resolveCanonicalPlaytimeUid8(const char* uid8)
    {
        if (isOwnerProfileUid(uid8))
            return "owner001";
        return aura::SanitizeProfileUid8(uid8);
    }

    bool readFatFileBounded(const char* path, u32 maxBytes, std::string& out)
    {
        out.clear();
        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;

        const u32 sz = static_cast<u32>(f.GetSize());
        if (sz == 0 || sz > maxBytes)
        {
            f.Close();
            return false;
        }

        out.resize(sz);
        u32 bytesRead = 0;
        if (f.Read(out.data(), sz, bytesRead) != FR_OK || bytesRead != sz)
        {
            f.Close();
            out.clear();
            return false;
        }
        return f.Close() == FR_OK;
    }

    bool validatePlaytimeJsonFile(const char* path, void*)
    {
        std::string raw;
        if (!readFatFileBounded(path, kMaxPlaytimeFileBytes, raw))
            return false;
        aura::ProfilePlaytimeDoc doc{};
        return aura::ParseProfilePlaytimeJson(raw, doc);
    }

    bool isValidLegacyPlaytimeTxtContent(std::string_view raw)
    {
        if (raw.empty())
            return false;
        size_t pos = 0;
        while (pos < raw.size())
        {
            size_t end = raw.find('\n', pos);
            if (end == std::string_view::npos)
                end = raw.size();
            std::string_view line = raw.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);

            for (unsigned char c : line)
            {
                if (c < 0x20u && c != '\t')
                    return false;
            }

            if (!line.empty() && line.front() != '#')
            {
                const size_t eq = line.find('=');
                if (eq == std::string_view::npos || eq == 0)
                    return false;
                std::string_view val = line.substr(eq + 1);
                while (!val.empty() && (val.front() == ' ' || val.front() == '\t'))
                    val.remove_prefix(1);
                while (!val.empty() && (val.back() == ' ' || val.back() == '\t'))
                    val.remove_suffix(1);
                if (val.empty())
                    return false;
                for (unsigned char c : val)
                {
                    if (c < '0' || c > '9')
                        return false;
                }
            }

            pos = end + 1;
        }
        return true;
    }

    bool validateLegacyPlaytimeTxtFile(const char* path, void*)
    {
        std::string raw;
        if (!readFatFileBounded(path, kMaxPlaytimeFileBytes, raw))
            return false;
        return isValidLegacyPlaytimeTxtContent(raw);
    }

    bool loadOrMigratePlaytimeDoc(
        const std::string& cleanUid,
        aura::ProfilePlaytimeDoc& outDoc,
        bool& outJsonExisted,
        bool& outMigratedFromLegacy)
    {
        outDoc = aura::ProfilePlaytimeDoc{};
        outDoc.uid8 = cleanUid;
        outJsonExisted = false;
        outMigratedFromLegacy = false;

        const std::string jsonPath = aura::ProfilePaths::PlaytimePath(cleanUid);
        if (hasAnyFileOrSidecar(jsonPath.c_str()))
        {
            outJsonExisted = true;
            if (!AtomicFatFile::RecoverValidated(jsonPath.c_str(), validatePlaytimeJsonFile, nullptr))
                return false;

            std::string raw;
            if (!readFatFileBounded(jsonPath.c_str(), kMaxPlaytimeFileBytes, raw))
                return false;

            if (!aura::ParseProfilePlaytimeJson(raw, outDoc) ||
                (raw.find("\"uid8\"") != std::string::npos && outDoc.uid8 != cleanUid))
                return false;

            outDoc.uid8 = cleanUid;
            return true;
        }

        std::vector<std::string> legacyCandidates;
        legacyCandidates.push_back(std::string("/_aura/p/") + cleanUid + "/playtime.txt");
        if (cleanUid == "owner001")
        {
            legacyCandidates.push_back(kOwnerPlaytimeLegacyTxtPath);
            legacyCandidates.push_back(kPicoPlaytimeLegacyTxtPath);
        }

        for (const std::string& txtPath : legacyCandidates)
        {
            if (!hasAnyFileOrSidecar(txtPath.c_str()))
                continue;

            if (!AtomicFatFile::RecoverValidated(txtPath.c_str(), validateLegacyPlaytimeTxtFile, nullptr))
                return false;

            std::string rawTxt;
            if (!readFatFileBounded(txtPath.c_str(), kMaxPlaytimeFileBytes, rawTxt))
                return false;
            if (!isValidLegacyPlaytimeTxtContent(rawTxt))
                return false;

            aura::ProfilePlaytimeDoc parsedTxt{};
            if (!aura::ParseLegacyPlaytimeTxt(rawTxt, cleanUid, parsedTxt))
                return false;

            for (const auto& entry : parsedTxt.entries)
            {
                bool merged = false;
                for (auto& existing : outDoc.entries)
                {
                    if (existing.id == entry.id)
                    {
                        existing.playMinutes = std::max(existing.playMinutes, entry.playMinutes);
                        existing.playCount = std::max(existing.playCount, entry.playCount);
                        merged = true;
                        break;
                    }
                }
                if (!merged)
                    outDoc.entries.push_back(entry);
            }
            outMigratedFromLegacy = true;
        }

        return true;
    }

    u32 fnv1a32Update(u32 h, const void* data, size_t len)
    {
        const u8* p = static_cast<const u8*>(data);
        for (size_t i = 0; i < len; ++i)
        {
            h ^= static_cast<u32>(p[i]);
            h *= 16777619u;
        }
        return h;
    }

    void generateLaunchSessionId(
        const char* uid8,
        const char* gameCode,
        const char* romPath,
        const char* savePath,
        u8 saveSlot,
        time_t nowTime,
        char* outSessionId,
        size_t outSize)
    {
        if (!outSessionId || outSize == 0)
            return;

        static u32 sSessionSeq = 0;
        ++sSessionSeq;

        char code[5]{};
        size_t cw = 0;
        if (gameCode)
        {
            for (size_t i = 0; gameCode[i] != '\0' && cw < 4; ++i)
            {
                unsigned char uc = static_cast<unsigned char>(gameCode[i]);
                if ((uc >= '0' && uc <= '9') || (uc >= 'A' && uc <= 'Z'))
                    code[cw++] = static_cast<char>(uc);
                else if (uc >= 'a' && uc <= 'z')
                    code[cw++] = static_cast<char>(uc - 'a' + 'A');
            }
        }
        if (cw == 0)
            StringUtil::Copy(code, "GAME", sizeof(code));
        else
            code[cw] = '\0';

        u32 h = 2166136261u;
        if (uid8) h = fnv1a32Update(h, uid8, strlen(uid8));
        if (romPath) h = fnv1a32Update(h, romPath, strlen(romPath));
        if (savePath) h = fnv1a32Update(h, savePath, strlen(savePath));
        h = fnv1a32Update(h, &saveSlot, sizeof(saveSlot));
        const u64 t64 = static_cast<u64>(nowTime);
        h = fnv1a32Update(h, &t64, sizeof(t64));
        const clock_t clk = clock();
        h = fnv1a32Update(h, &clk, sizeof(clk));
        h = fnv1a32Update(h, &sSessionSeq, sizeof(sSessionSeq));

        mini_snprintf(
            outSessionId,
            static_cast<unsigned int>(outSize),
            "%s_%08lx_%08lx",
            code,
            static_cast<unsigned long>(h),
            static_cast<unsigned long>(sSessionSeq));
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

    const AtomicFatFile::FatProbeStatus globalProbe = AtomicFatFile::ProbeFile(kNdsBootstrapGlobalIni);
    if (globalProbe == AtomicFatFile::FatProbeStatus::Error)
        return false;

    if (globalProbe == AtomicFatFile::FatProbeStatus::Regular)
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
        const AtomicFatFile::FatProbeStatus bakProbe = AtomicFatFile::ProbeFile(kNdsBootstrapBackupIni);
        if (bakProbe == AtomicFatFile::FatProbeStatus::Error)
            return false;
        if (bakProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(kNdsBootstrapBackupIni) != FR_OK)
            return false;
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
    if (AtomicFatFile::RecoverValidatedStatus(kNdsBootstrapGlobalIni, validateFatNonEmptyFile, nullptr) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    }
    if (AtomicFatFile::RecoverValidatedStatus(kNdsBootstrapBackupIni, validateFatNonEmptyFile, nullptr) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    }
    if (AtomicFatFile::RecoverValidatedStatus(kNdsBootstrapTxJson, validateNdsBootstrapTxFatFile, nullptr) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    }

    const AtomicFatFile::FatProbeStatus txProbe = AtomicFatFile::ProbeFile(kNdsBootstrapTxJson);
    if (txProbe == AtomicFatFile::FatProbeStatus::Error)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    if (txProbe == AtomicFatFile::FatProbeStatus::Absent)
        return NdsBootstrapRestoreStatus::Clean;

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
    if (f.Close() != FR_OK || !readOk)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;

    NdsBootstrapTxRecord tx{};
    if (!parseNdsBootstrapTxJson(raw, tx))
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;

    const AtomicFatFile::FatProbeStatus liveProbe = AtomicFatFile::ProbeFile(kNdsBootstrapGlobalIni);
    if (liveProbe == AtomicFatFile::FatProbeStatus::Error)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    const bool liveExists = (liveProbe == AtomicFatFile::FatProbeStatus::Regular);
    if (liveExists)
    {
        std::string liveSha;
        if (!computeFatFileSha256Hex(kNdsBootstrapGlobalIni, liveSha))
            return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
        if (liveSha != tx.stagedSha256)
        {
            if (!(tx.originalExisted && liveSha == tx.originalSha256))
            {
                const AtomicFatFile::FatProbeStatus bakProbe = AtomicFatFile::ProbeFile(kNdsBootstrapBackupIni);
                if (bakProbe == AtomicFatFile::FatProbeStatus::Error)
                    return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
                if (bakProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(kNdsBootstrapBackupIni) != FR_OK)
                    return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
                if (f_unlink(kNdsBootstrapTxJson) != FR_OK)
                    return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
                return NdsBootstrapRestoreStatus::SkippedExternalModification;
            }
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
        if (f_unlink(kNdsBootstrapTxJson) != FR_OK)
            return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
        if (f_unlink(kNdsBootstrapBackupIni) != FR_OK)
            return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
        return NdsBootstrapRestoreStatus::RestoredOriginal;
    }

    if (liveExists && f_unlink(kNdsBootstrapGlobalIni) != FR_OK)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;

    const AtomicFatFile::FatProbeStatus bakProbe = AtomicFatFile::ProbeFile(kNdsBootstrapBackupIni);
    if (bakProbe == AtomicFatFile::FatProbeStatus::Error)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    if (bakProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(kNdsBootstrapBackupIni) != FR_OK)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    if (f_unlink(kNdsBootstrapTxJson) != FR_OK)
        return NdsBootstrapRestoreStatus::FailedPreserveEvidence;
    return NdsBootstrapRestoreStatus::RemovedStagedOriginalAbsent;
}

bool RecordRasalopaPlaytimeSession(const char* gameCode, u32 durationMinutes)
{
    return RecordRasalopaPlaytimeSessionForProfile("owner001", gameCode, durationMinutes, nullptr);
}

u32 LoadRasalopaPlaytimeTotal(const char* gameCode)
{
    return LoadRasalopaPlaytimeTotalForProfile("owner001", gameCode);
}

bool RecordRasalopaPlaytimeSessionForProfile(
    const char* uid8,
    const char* gameCode,
    u32 durationMinutes,
    const char* sessionId)
{
    if (!gameCode || gameCode[0] == '\0')
        return false;

    const std::string cleanUid = resolveCanonicalPlaytimeUid8(uid8);
    aura::ProfilePlaytimeDoc doc{};
    bool jsonExisted = false;
    bool migratedFromLegacy = false;
    if (!loadOrMigratePlaytimeDoc(cleanUid, doc, jsonExisted, migratedFromLegacy))
        return false;

    const std::string_view sidView = (sessionId && sessionId[0] != '\0')
        ? std::string_view(sessionId)
        : std::string_view{};

    if (!sidView.empty() &&
        std::find(doc.appliedSessions.begin(), doc.appliedSessions.end(), sidView) != doc.appliedSessions.end())
    {
        return true;
    }

    if (durationMinutes > INT32_MAX) return false;
    for (const auto& entry : doc.entries) {
        if (entry.id == gameCode && (entry.playMinutes > INT32_MAX - durationMinutes || entry.playCount >= INT32_MAX)) return false;
    }
    if (!aura::CreditPlaytimeSessionIdempotent(doc, gameCode, durationMinutes, sidView))
        return false;

    const std::string json = aura::SerializeProfilePlaytimeJson(doc);
    if (json.size() > kMaxPlaytimeFileBytes)
        return false;

    const std::string jsonPath = aura::ProfilePaths::PlaytimePath(cleanUid);
    return AtomicFatFile::WriteValidated(
        jsonPath.c_str(),
        json.data(),
        static_cast<u32>(json.size()),
        validatePlaytimeJsonFile,
        nullptr);
}

u32 LoadRasalopaPlaytimeTotalForProfile(const char* uid8, const char* gameCode)
{
    if (!gameCode || gameCode[0] == '\0')
        return 0;

    const std::string cleanUid = resolveCanonicalPlaytimeUid8(uid8);
    aura::ProfilePlaytimeDoc doc{};
    bool jsonExisted = false;
    bool migratedFromLegacy = false;
    if (!loadOrMigratePlaytimeDoc(cleanUid, doc, jsonExisted, migratedFromLegacy))
        return 0;

    if (!jsonExisted && migratedFromLegacy)
    {
        const std::string json = aura::SerializeProfilePlaytimeJson(doc);
        if (json.size() <= kMaxPlaytimeFileBytes)
        {
            const std::string jsonPath = aura::ProfilePaths::PlaytimePath(cleanUid);
            AtomicFatFile::WriteValidated(
                jsonPath.c_str(),
                json.data(),
                static_cast<u32>(json.size()),
                validatePlaytimeJsonFile,
                nullptr);
        }
    }

    return aura::LookupPlaytimeMinutes(doc, gameCode);
}

bool SaveAuraLaunchStateAtomic(const AuraLaunchState& state)
{
    AtomicFatFile::EnsureParentDirectories(kLaunchStatePath);
#if !defined(__NDS__)
    const auto& faults = HostFs::MutableFaults();
    const bool hasFault =
        matchesFaultFilter(kLaunchStatePath, faults.failWriteContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failSyncContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failRenameContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failStatContains) ||
        matchesFaultFilter(".part", faults.failWriteContains) ||
        matchesFaultFilter(".part", faults.failSyncContains);
    if (!hasFault)
    {
        std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
        return aura_save_launch_state_atomic(hostPath.c_str(), &state);
    }
#endif
    char jsonBuf[1024]{};
    if (!aura_serialize_launch_state_json(&state, jsonBuf, sizeof(jsonBuf)))
        return false;
    return AtomicFatFile::WriteValidated(
        kLaunchStatePath,
        jsonBuf,
        static_cast<u32>(strlen(jsonBuf)),
        validateLaunchStateFile,
        nullptr);
}

AuraLaunchPeekStatus LoadAuraLaunchStatePeekStatus(AuraLaunchState& outState)
{
    memset(&outState, 0, sizeof(outState));
#if !defined(__NDS__)
    const auto& faults = HostFs::MutableFaults();
    const bool hasFault =
        matchesFaultFilter(kLaunchStatePath, faults.failReadContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failStatContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failUnlinkContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failRenameContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.corruptReadExactPath);
    if (!hasFault)
    {
        std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
        return aura_peek_launch_state_status(hostPath.c_str(), &outState);
    }
#endif
    LaunchValidateCtx valCtx{};
    if (AtomicFatFile::RecoverValidatedStatus(kLaunchStatePath, validateLaunchStateFile, &valCtx) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        if (valCtx.sawIoError)
            return AURA_LAUNCH_PEEK_IO_ERROR;
        return (AtomicFatFile::ProbeFile(kLaunchStatePath) == AtomicFatFile::FatProbeStatus::Regular)
            ? AURA_LAUNCH_PEEK_CORRUPT
            : AURA_LAUNCH_PEEK_IO_ERROR;
    }

    const AtomicFatFile::FatProbeStatus probe = AtomicFatFile::ProbeFile(kLaunchStatePath);
    if (probe == AtomicFatFile::FatProbeStatus::Absent)
        return AURA_LAUNCH_PEEK_MISSING;
    if (probe == AtomicFatFile::FatProbeStatus::Error)
        return AURA_LAUNCH_PEEK_IO_ERROR;

    File f;
    if (f.Open(kLaunchStatePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return AURA_LAUNCH_PEEK_IO_ERROR;
    u32 sz = static_cast<u32>(f.GetSize());
    if (sz == 0 || sz >= 1024)
    {
        f.Close();
        return AURA_LAUNCH_PEEK_CORRUPT;
    }
    char buf[1024]{};
    u32 bytesRead = 0;
    const bool readOk = (f.Read(buf, sz, bytesRead) == FR_OK && bytesRead == sz);
    if (f.Close() != FR_OK || !readOk)
        return AURA_LAUNCH_PEEK_IO_ERROR;
    buf[bytesRead < sizeof(buf) ? bytesRead : (sizeof(buf) - 1)] = '\0';
    return aura_parse_launch_state_json(buf, &outState)
        ? AURA_LAUNCH_PEEK_OK
        : AURA_LAUNCH_PEEK_CORRUPT;
}

bool LoadAuraLaunchStatePeek(AuraLaunchState& outState)
{
    return LoadAuraLaunchStatePeekStatus(outState) == AURA_LAUNCH_PEEK_OK;
}

bool AckAuraLaunchState()
{
#if !defined(__NDS__)
    const auto& faults = HostFs::MutableFaults();
    const bool hasFault =
        matchesFaultFilter(kLaunchStatePath, faults.failUnlinkContains) ||
        matchesFaultFilter(kLaunchStatePath, faults.failStatContains);
    if (!hasFault)
    {
        std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
        return aura_ack_launch_state(hostPath.c_str());
    }
#endif
    const std::string partPath = std::string(kLaunchStatePath) + ".part";
    const std::string bakPath = std::string(kLaunchStatePath) + ".bak";
    const AtomicFatFile::FatProbeStatus partProbe = AtomicFatFile::ProbeFile(partPath.c_str());
    const AtomicFatFile::FatProbeStatus bakProbe = AtomicFatFile::ProbeFile(bakPath.c_str());
    const AtomicFatFile::FatProbeStatus mainProbe = AtomicFatFile::ProbeFile(kLaunchStatePath);
    if (partProbe == AtomicFatFile::FatProbeStatus::Error ||
        bakProbe == AtomicFatFile::FatProbeStatus::Error ||
        mainProbe == AtomicFatFile::FatProbeStatus::Error)
    {
        return false;
    }
    if (partProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(partPath.c_str()) != FR_OK)
        return false;
    if (bakProbe == AtomicFatFile::FatProbeStatus::Regular && f_unlink(bakPath.c_str()) != FR_OK)
        return false;
    if (mainProbe == AtomicFatFile::FatProbeStatus::Regular)
        return f_unlink(kLaunchStatePath) == FR_OK;
    return true;
}

bool LoadAndConsumeAuraLaunchState(AuraLaunchState& outState)
{
    const AuraLaunchPeekStatus st = LoadAuraLaunchStatePeekStatus(outState);
    if (st == AURA_LAUNCH_PEEK_OK)
        return AckAuraLaunchState();
    if (st == AURA_LAUNCH_PEEK_CORRUPT)
        (void)quarantineCorruptLaunchState();
    return false;
}

bool ConsumeLaunchStateAndCreditPlaytime(u32 playFrames, AuraLaunchState* outConsumedState)
{
    AuraLaunchState st{};
    const AuraLaunchPeekStatus peekStatus = LoadAuraLaunchStatePeekStatus(st);
    if (peekStatus == AURA_LAUNCH_PEEK_MISSING)
        return false;
    if (peekStatus == AURA_LAUNCH_PEEK_IO_ERROR)
        return false;
    if (peekStatus == AURA_LAUNCH_PEEK_CORRUPT)
    {
        (void)quarantineCorruptLaunchState();
        return false;
    }

    // A previous attempt can have stored the measurement durably before a power loss.
    // Reboots must not replace it with a different loader response.
    const u32 effectiveFrames = st.playFramesPending ? st.playFramesPending : playFrames;
    if (effectiveFrames > 24u * 60u * 3600u ||
        resolveCanonicalPlaytimeUid8(st.uid8) != st.uid8) return false;
    if (playFrames > 0u && !st.playFramesPending)
    {
        st.playFramesPending = playFrames;
        if (!SaveAuraLaunchStateAtomic(st))
            return false;
    }

    if (outConsumedState)
        *outConsumedState = st;

    if (!st.valid || st.gameCode[0] == '\0')
    {
        (void)quarantineCorruptLaunchState();
        return false;
    }

    if (effectiveFrames == 0u)
    {
        return AckAuraLaunchState();
    }

    // No clock subtraction. Only whole minutes actually returned by the loader count.
    // Older launch records lack a session ID. Derive a stable replay key for those.
    if (!st.sessionId[0]) {
        u32 hash = fnv1a32Update(2166136261u, st.romPath, strlen(st.romPath));
        hash = fnv1a32Update(hash, st.gameCode, strlen(st.gameCode));
        hash = fnv1a32Update(hash, &st.launchedAtUtc, sizeof(st.launchedAtUtc));
        hash = fnv1a32Update(hash, &effectiveFrames, sizeof(effectiveFrames));
        mini_snprintf(st.sessionId, sizeof(st.sessionId), "legacy_%08lx", static_cast<unsigned long>(hash));
    }
    const u32 minutes = effectiveFrames / 3600u;
    if (!RecordRasalopaPlaytimeSessionForProfile(st.uid8, st.gameCode, minutes, st.sessionId))
        return false;

    return AckAuraLaunchState();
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
    const time_t nowTime = time(nullptr);
    state.launchedAtUtc = (nowTime > 0) ? static_cast<uint64_t>(nowTime) : 0ULL;
    generateLaunchSessionId(
        state.uid8,
        state.gameCode,
        state.romPath,
        state.savePath,
        saveSlot,
        nowTime,
        state.sessionId,
        sizeof(state.sessionId));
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

namespace {
constexpr size_t kActivityBytes = 32768;

bool readActivity(const char* file, const char* uid, ProfileActivity* out)
{
    std::string raw;
    if (!readFatFileBounded(file, kActivityBytes, raw)) return false;
    DynamicJsonDocument json(kActivityBytes);
    if (deserializeJson(json, raw.data(), raw.size()) != DeserializationError::Ok ||
        (json["schema"] | 0) != 1 || strcmp(json["uid8"] | "", uid)) return false;
    auto games = json["games"].as<JsonArrayConst>();
    auto days = json["days"].as<JsonArrayConst>();
    if (games.isNull() || days.isNull() || games.size() > AppSettings::MAX_GAME_META ||
        days.size() > AppSettings::MAX_DAILY_LOG) return false;
    for (auto g : games) {
        const char* id = g["id"] | "";
        const char* title = g["title"] | "";
        if (!*id || strlen(id) > 255 || strlen(title) > 47 ||
            !g["count"].is<u32>() || !g["first"].is<u16>() || !g["last"].is<u16>()) return false;
        if (out) out->games.push_back({id,title,g["count"].as<u32>(),0,g["first"].as<u16>(),g["last"].as<u16>(),g["pathHash"] | static_cast<u32>(0)});
    }
    for (auto d : days) {
        if (!d["day"].is<u16>() || !d["count"].is<u16>()) return false;
        if (out) out->days.push_back({d["day"].as<u16>(),d["count"].as<u16>()});
    }
    return true;
}

bool validateActivity(const char* file, void* uid)
{
    return readActivity(file, static_cast<const char*>(uid), nullptr);
}

bool localActivity(const char* uid, std::string& path, ProfileActivity& out)
{
    if (!uid || !*uid || aura::SanitizeProfileUid8(uid) != uid) return false;
    path = aura::ProfilePaths::ProfileDir(uid) + "/activity.json";
    if (!hasAnyFileOrSidecar(path.c_str())) return true;
    return AtomicFatFile::RecoverValidated(path.c_str(), validateActivity, const_cast<char*>(uid)) &&
        readActivity(path.c_str(), uid, &out);
}
} // namespace

bool LoadProfileActivity(const char* uid, ProfileActivity& out)
{
    out = {};
    ProfileActivity activity;
    std::string path;
    if (!localActivity(uid, path, activity)) return false;
    aura::ProfilePlaytimeDoc doc;
    bool existed = false, migrated = false;
    if (!loadOrMigratePlaytimeDoc(uid, doc, existed, migrated)) return false;
    // The local handoff and quick-return counters overlap. Never add them.
    const auto localCount = activity.games.size();
    for (auto& e : doc.entries) {
        if (!e.playCount && !e.playMinutes) continue;
        const auto end = activity.games.begin() + localCount;
        const auto found = std::find_if(activity.games.begin(), end, [&](const auto& g){ return g.id == e.id; });
        if (found != end) {
            found->playCount = std::max(found->playCount, static_cast<u32>(e.playCount));
            found->playMinutes = e.playMinutes;
        } else {
            activity.games.push_back({std::move(e.id), {}, e.playCount, e.playMinutes, 0, 0});
        }
    }
    out = std::move(activity);
    return true;
}

bool AddProfileMinutes(const char* uid, const std::string& id, u32 previous, u32 extra)
{
    if (!uid || !*uid || id.empty() || !extra || extra > 1440 ||
        resolveCanonicalPlaytimeUid8(uid) != uid || previous > INT32_MAX - extra) return false;
    ProfileActivity activity;
    std::string file;
    if (!localActivity(uid, file, activity) ||
        std::none_of(activity.games.begin(), activity.games.end(), [&](const auto& row) {
            return row.id == id && row.playCount;
        })) return false;

    // Do not mix hand-entered minutes with a return receipt awaiting recovery.
    AuraLaunchState pending{};
    if (LoadAuraLaunchStatePeekStatus(pending) != AURA_LAUNCH_PEEK_MISSING) return false;
    aura::ProfilePlaytimeDoc doc;
    bool existed = false, migrated = false;
    if (!loadOrMigratePlaytimeDoc(uid, doc, existed, migrated) ||
        doc.uid8 != uid || doc.schemaVersion != doc.kSchemaVersion) return false;
    aura::ProfilePlaytimeEntry* found = nullptr;
    for (auto& row : doc.entries) {
        if (row.id != id) continue;
        if (found || row.playMinutes != previous) return false;
        found = &row;
    }
    if (found) found->playMinutes += extra;
    else if (!previous) doc.entries.push_back({id, 0, extra});
    else return false;
    const auto raw = aura::SerializeProfilePlaytimeJson(doc);
    if (raw.size() > kMaxPlaytimeFileBytes) return false;
    const auto path = aura::ProfilePaths::PlaytimePath(uid);
    return AtomicFatFile::WriteValidated(path.c_str(), raw.data(), static_cast<u32>(raw.size()),
        validatePlaytimeJsonFile, nullptr);
}

bool RecordProfileLaunch(const char* uid, const char* gameCode, const char* path, u16 today)
{
    ProfileActivity activity;
    std::string file;
    if (!path || !*path || strlen(path) > 255 || !localActivity(uid, file, activity)) return false;
    const char* id = gameCode && *gameCode ? gameCode : path;
    auto& games = activity.games;
    const auto it = std::find_if(games.begin(), games.end(), [&](const auto& g){return g.id == id;});
    ProfileActivityRow row;
    if (it != games.end()) {
        row = std::move(*it);
        games.erase(it);
    } else {
        row.id = id;
        if (games.size() >= AppSettings::MAX_GAME_META) games.erase(games.begin());
    }
    const char* slash = strrchr(path, '/');
    char title[48]{};
    StringUtil::CleanRomDisplayName(title, slash ? slash + 1 : path, sizeof(title));
    row.title = title;
    row.pathHash = aura_fnv32_path(path);
    if (row.playCount < UINT32_MAX) ++row.playCount;
    if (today) {
        if (!row.firstPlayedDate) row.firstPlayedDate = today;
        row.lastPlayedDate = today;
        AppSettings dates;
        dates.dailyLog.swap(activity.days);
        dates.RecordDailyLaunch(today);
        dates.dailyLog.swap(activity.days);
    }
    games.push_back(std::move(row));
    DynamicJsonDocument json(kActivityBytes);
    json["schema"] = 1;
    json["uid8"] = uid;
    auto rows = json.createNestedArray("games");
    for (const auto& game : games) {
        auto g = rows.createNestedObject();
        g["id"] = game.id.c_str();
        g["title"] = game.title.c_str();
        g["count"] = game.playCount;
        g["first"] = game.firstPlayedDate;
        g["last"] = game.lastPlayedDate;
        g["pathHash"] = game.pathHash;
    }
    auto days = json.createNestedArray("days");
    for (const auto& day : activity.days) {
        auto d = days.createNestedObject();
        d["day"] = day.packedDate;
        d["count"] = day.launches;
    }
    const auto n = measureJson(json);
    if (!n || n > kActivityBytes || json.overflowed()) return false;
    std::string raw(n,' ');
    if (serializeJson(json, raw.data(), n) != n) return false;
    AtomicFatFile::EnsureParentDirectories(file.c_str());
    return AtomicFatFile::WriteValidated(file.c_str(), raw.data(), n, validateActivity, const_cast<char*>(uid));
}

void ApplyProfilePlayCounts(const ProfileActivity& activity, AppSettings& settings)
{
    for (auto& meta : settings.gameMeta) {
        meta.hasProfileCount = true;
        meta.profileCount = 0;
        const u32 key = aura_fnv32_path(meta.path.GetString());
        for (const auto& game : activity.games) {
            if (game.pathHash && game.pathHash == key) {
                meta.profileCount = static_cast<u16>(std::min<u32>(game.playCount, 65535));
                break;
            }
        }
    }
}
