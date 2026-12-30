#include "Sha256.h"

#include <windows.h>
#include <bcrypt.h>

#include <cstdio>
#include <fstream>
#include <vector>

#pragma comment(lib, "bcrypt")

namespace limitssenet {

std::string Sha256FileHex(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return {};

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::string result;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
        if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
            std::vector<UCHAR> buf(64 * 1024);
            bool streamOk = true;
            while (streamOk) {
                f.read(reinterpret_cast<CHAR*>(buf.data()), static_cast<std::streamsize>(buf.size()));
                const std::streamsize n = f.gcount();
                if (n > 0) {
                    if (BCryptHashData(hash, buf.data(), static_cast<ULONG>(n), 0) != 0) {
                        streamOk = false;
                    }
                } else if (f.eof()) {
                    break;
                } else {
                    streamOk = false;
                }
            }
            if (streamOk) {
                UCHAR digest[32]; // SHA-256 hat immer 32 Bytes.
                if (BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
                    char hex[3] = {};
                    result.reserve(64);
                    for (int i = 0; i < 32; ++i) {
                        std::snprintf(hex, sizeof(hex), "%02x", digest[i]);
                        result += hex;
                    }
                    ok = true;
                }
            }
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return ok ? result : std::string();
}

} // namespace limitssenet