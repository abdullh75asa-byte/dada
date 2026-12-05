#pragma once
#include <string>

namespace Lua {
    bool Init();
    void Refresh();
    bool Ready();
    bool NativesOk();
    void Exec(const std::string& code);            // بتتحول لطابور
    void Snapshot(std::string& esp, std::string& players, std::string& out);
    const char* Status();
    void Shutdown();
}