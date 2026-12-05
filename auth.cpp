#include "auth.h"
#include <windows.h>
#include <winhttp.h>
#include <nlohmann/json.hpp>
#include <string>
#include <random>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static const std::string SECRET = "vjmitestauthenc2076";

static std::string HttpGet(const std::wstring& path) {
    std::string out;
    HINTERNET s = WinHttpOpen(L"arya/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0);
    if (!s) return out;
    WinHttpSetTimeouts(s, 3000, 3000, 3000, 5000);
    HINTERNET c = WinHttpConnect(s, L"aryamenu.lol", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (c) {
        HINTERNET r = WinHttpOpenRequest(c, L"GET", path.c_str(), 0, 0, 0, WINHTTP_FLAG_SECURE);
        if (r && WinHttpSendRequest(r, 0, 0, 0, 0, 0, 0) && WinHttpReceiveResponse(r, 0)) {
            DWORD av = 0;
            do {
                av = 0;
                if (!WinHttpQueryDataAvailable(r, &av)) break;
                if (!av) break;
                std::string b(av, 0);
                DWORD rd = 0;
                if (!WinHttpReadData(r, b.data(), av, &rd) || !rd) break;
                out.append(b.data(), rd);
            } while (av);
        }
        if (r) WinHttpCloseHandle(r);
        WinHttpCloseHandle(c);
    }
    WinHttpCloseHandle(s);
    return out;
}

static std::string Enc(const std::string& d, size_t seedLen) {
    if (d.empty()) return "";
    unsigned seed = (unsigned)(seedLen % 251) + 7;
    std::string o; char b[4];
    for (size_t i = 0; i < d.size(); ++i) {
        unsigned char k = (unsigned char)((seed + (i + 1) * 31) % 256);
        snprintf(b, sizeof b, "%02X", (unsigned char)d[i] ^ k); o += b;
    }
    return o;
}

static std::string Sig(const std::string& key, const std::string& nonce) {
    std::string c = key + "|" + nonce + "|" + SECRET;
    double h = 0;
    for (unsigned char ch : c) { h = (double)((long long)h ^ ch); h = fmod(h * 31.0, 2147483647.0); }
    char tmp[64]; snprintf(tmp, sizeof tmp, "%.14g", fabs(h));
    std::string out;
    for (char* p = tmp; *p; ++p) { char b[4]; snprintf(b, sizeof b, "%02X", ((*p - '0') + 13) % 256); out += b; }
    for (size_t i = 0; i < c.size() && i < 50; ++i) { char b[8]; snprintf(b, sizeof b, "%03d", ((unsigned char)c[i] + (int)i + 1) % 1000); out += b; }
    return out;
}

// يشيل أي حاجة مش hex (سطور جديدة / مسافات) قبل فك التشفير
static std::string OnlyHex(const std::string& s) {
    std::string o; o.reserve(s.size());
    for (char ch : s) {
        if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')) o += ch;
    }
    if (o.size() & 1) o.pop_back();
    return o;
}

AuthResult Auth(const std::string& key) {
    AuthResult r{};
    if (key.empty() || key == "PUT_YOUR_KEY_HERE") { r.err = "no key"; return r; }

    std::mt19937_64 rng(std::chrono::steady_clock::now().time_since_epoch().count());
    std::string nonce;
    for (int i = 0; i < 19; ++i) nonce += char('0' + rng() % 10);

    size_t seedLen = key.size() + nonce.size() + SECRET.size();
    std::string packed = "A|" + key + "|" + nonce + "|" + Sig(key, nonce);
    std::string payload = Enc(packed, seedLen);

    std::string resp = HttpGet(L"/api/auth?vjmi=" + std::wstring(payload.begin(), payload.end()));
    resp = OnlyHex(resp);
    if (resp.empty()) { r.err = "no response"; return r; }

    std::string dec; unsigned seed = (unsigned)(seedLen % 251) + 7;
    for (size_t i = 0; i + 1 < resp.size(); i += 2) {
        int b = (int)strtol(resp.substr(i, 2).c_str(), 0, 16);
        unsigned char k = (unsigned char)((seed + (i / 2 + 1) * 31) % 256);
        dec += (char)(b ^ k);
    }
    try {
        auto j = nlohmann::json::parse(dec);
        if (j.value("status", "") != "ok") { r.err = "invalid key"; return r; }
        r.ok = true;
        r.user = j["discord"].value("username", "user");
        r.days = j.value("days_left", 0);
    }
    catch (...) { r.err = "decode"; }
    return r;
}