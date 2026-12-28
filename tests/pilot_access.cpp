// Linux CI bridge to the exact credential reader and proof used by FlightLink.
// Only synthetic pairings of a binary challenge and a disposable JSON file.
#include "../Unreal/Source/Dorbit/PilotProof.h"
#include <cstdio>

int main()
{
    using namespace DorbitFlight::PilotAccess;
    Challenge challenge;
    Credential credential;
    Response response;
    char text[1025];
    if (std::fread(&challenge, sizeof(challenge), 1, stdin) != 1) return 1;
    const auto size = std::fread(text, 1, sizeof(text), stdin);
    if (size == sizeof(text) || std::ferror(stdin) ||
        !parseCredential({text, size}, credential) || !answer(credential, challenge, response)) return 1;
    return std::fwrite(&response, sizeof(response), 1, stdout) == 1 ? 0 : 1;
}
