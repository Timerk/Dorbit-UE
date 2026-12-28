#pragma once

#include "PilotAccess.h"
#include <cstring>

#ifdef THIRD_PARTY_INCLUDES_START
#define UI UI_ST
THIRD_PARTY_INCLUDES_START
#endif
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#ifdef THIRD_PARTY_INCLUDES_END
THIRD_PARTY_INCLUDES_END
#undef UI
#endif

namespace DorbitFlight::PilotAccess
{
inline bool sha256(std::string_view text, Digest& result)
{
    unsigned size = 0;
    return EVP_Digest(text.data(), text.size(), result.data(), &size, EVP_sha256(), nullptr) == 1 &&
        size == result.size();
}

inline bool prove(const Digest& verifier, const Digest& nonce, Digest& result)
{
    unsigned size = 0;
    return HMAC(EVP_sha256(), verifier.data(), int(verifier.size()), nonce.data(), nonce.size(),
        result.data(), &size) && size == result.size();
}

// Accept the two plain ASCII strings written by the operator tool, in either
// order. Never pass malformed secret-bearing text to a logging JSON reader.
inline bool parseCredential(std::string_view text, Credential& result)
{
    auto take = [&](char ch)
    {
        const auto pos = text.find_first_not_of(" \t\r\n");
        if (pos == text.npos || text[pos] != ch) return false;
        text.remove_prefix(pos + 1);
        return true;
    };
    auto quoted = [&](std::string_view& value)
    {
        if (!take('"')) return false;
        const auto pos = text.find('"');
        if (pos == text.npos) return false;
        value = text.substr(0, pos);
        text.remove_prefix(pos + 1);
        return true;
    };
    std::string_view id, token;
    for (int i = 0; i < 2; ++i)
    {
        std::string_view name, value;
        if (!take(i ? ',' : '{') || !quoted(name) || !take(':') || !quoted(value)) return false;
        if (name == "id") id = value;
        else if (name == "token") token = value;
        else return false;
    }
    if (!take('}') || text.find_first_not_of(" \t\r\n") != text.npos ||
        !validId(id) || !validHex(token)) return false;
    result = {};
    std::memcpy(result.id, id.data(), id.size());
    // Godot hashes the lowercase token *text*, then signs the raw 32-byte nonce.
    return sha256(token, result.verifier);
}

inline bool answer(const Credential& credential, const Challenge& challenge, Response& response)
{
    if (challenge.magic != Challenge{}.magic || challenge.version != Version) return false;
    std::memcpy(response.id, credential.id, sizeof(response.id));
    return prove(credential.verifier, challenge.nonce, response.proof);
}
}
