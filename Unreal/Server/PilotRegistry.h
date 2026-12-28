#pragma once

#include "TradeStore.h"
#include "../Source/Dorbit/PilotAccess.h"
#include <sys/stat.h>
#ifndef DORBIT_PRIVATE_ONLY
#include "../Source/Dorbit/PilotProof.h"
#include <charconv>
#include <fstream>
#include <map>
#include <set>
#endif

namespace DorbitFlight::PilotAccess
{
// The authority holds TradeStore's directory lock for the registry's lifetime.
class Registry
{
#ifndef DORBIT_PRIVATE_ONLY
    struct Record
    {
        Digest verifier{};
        TradeStore::Key key{};
    };
    std::map<std::string, Record> pilots;

    bool load(const std::string& path)
    {
        std::ifstream file(path);
        std::string line;
        if (!std::getline(file, line) || line != "DorbitPilots1") return false;
        std::set<TradeStore::Key> keys;
        std::set<Digest> verifiers;
        while (std::getline(file, line))
        {
            if (line == "end")
                return !pilots.empty() && !file.eof() && file.peek() == EOF && !file.bad();
            const auto space = line.find(' ');
            if (space == line.npos) return false;
            const auto id = line.substr(0, space);
            const auto hex = line.substr(space + 1);
            if (!validId(id) || !validHex(hex)) return false;
            Record record;
            const char* byte = hex.data();
            for (auto& value : record.verifier)
            {
                if (std::from_chars(byte, byte + 2, value, 16).ec != std::errc{}) return false;
                byte += 2;
            }
            // Existing profile, trade and gate records all use a 128-bit key.
            // Derive it from the stable ID only, and check uniqueness at startup.
            Digest hash;
            if (!sha256(id, hash)) return false;
            std::memcpy(record.key.data(), hash.data(), sizeof(record.key));
            if (record.key == TradeStore::Key{} || !keys.insert(record.key).second ||
                !verifiers.insert(record.verifier).second || !pilots.emplace(id, record).second) return false;
        }
        return false;
    }
#endif

public:
    bool open(const std::string& root, bool issued)
    {
        const auto path = root + "/pilots.access";
        struct stat info{};
        if (lstat((path + ".tmp").c_str(), &info) == 0 || errno != ENOENT) return false;
        // A missing registry must not turn issued profiles into private ones.
        if (lstat((path + ".issued").c_str(), &info) == 0)
        {
            if (!issued || !S_ISREG(info.st_mode)) return false;
        }
        else if (issued || errno != ENOENT) return false;
        if (lstat(path.c_str(), &info) != 0) return !issued && errno == ENOENT;
        // Never allow private bearer keys to select profiles in an issued directory.
#ifdef DORBIT_PRIVATE_ONLY
        return false;
#else
        return issued && S_ISREG(info.st_mode) && !(info.st_mode & 0077) &&
            info.st_size > 0 && info.st_size <= 1024 * 1024 && load(path);
#endif
    }

    bool lookup(const std::string& id, TradeStore::Key& key) const
    {
#ifdef DORBIT_PRIVATE_ONLY
        (void)id; (void)key;
        return false;
#else
        const auto found = pilots.find(id);
        if (found == pilots.end()) return false;
        key = found->second.key;
        return true;
#endif
    }

    bool begin(Challenge& challenge) const
    {
#ifdef DORBIT_PRIVATE_ONLY
        (void)challenge;
        return false;
#else
        return RAND_bytes(challenge.nonce.data(), int(challenge.nonce.size())) == 1;
#endif
    }

    bool verify(const Challenge& challenge, const Response& response, TradeStore::Key& key) const
    {
#ifdef DORBIT_PRIVATE_ONLY
        (void)challenge; (void)response; (void)key;
        return false;
#else
        if (response.magic != Response{}.magic || response.version != Version) return false;
        std::string id(response.id, sizeof(response.id));
        while (!id.empty() && !id.back()) id.pop_back();
        const auto found = pilots.find(id);
        Digest expected;
        if (found == pilots.end() || !prove(found->second.verifier, challenge.nonce, expected) ||
            CRYPTO_memcmp(expected.data(), response.proof.data(), expected.size()) != 0) return false;
        key = found->second.key;
        return true;
#endif
    }
};
}
