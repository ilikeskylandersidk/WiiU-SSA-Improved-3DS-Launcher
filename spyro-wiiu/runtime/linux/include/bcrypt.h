#pragma once

// The three things the runtime asks Windows' bcrypt for, done by OpenSSL.

#include <windows.h>

#include <openssl/evp.h>

#include <cstring>

#define BCRYPT_SHA256_ALG_HANDLE EVP_sha256()
#define BCRYPT_MD5_ALG_HANDLE EVP_md5()
#define BCRYPT_AES_ECB_ALG_HANDLE nullptr

struct AesKey {
    unsigned char bytes[16];
};
using BCRYPT_KEY_HANDLE = AesKey*;

inline NTSTATUS BCryptHash(const EVP_MD* kind, void*, ULONG, const unsigned char* data, ULONG size,
                           unsigned char* out, ULONG) {
    return EVP_Digest(data, size, out, nullptr, kind, nullptr) == 1 ? 0 : -1;
}

inline NTSTATUS BCryptGenerateSymmetricKey(void*, BCRYPT_KEY_HANDLE* key, void*, ULONG, unsigned char* bytes,
                                           ULONG size, ULONG) {
    if (size != 16) return -1;
    *key = new AesKey;
    std::memcpy((*key)->bytes, bytes, 16);
    return 0;
}

inline void BCryptDestroyKey(BCRYPT_KEY_HANDLE key) { delete key; }

inline NTSTATUS BCryptDecrypt(BCRYPT_KEY_HANDLE key, unsigned char* in, ULONG size, void*, void*, ULONG,
                              unsigned char* out, ULONG, ULONG* written, ULONG) {
    EVP_CIPHER_CTX* context = EVP_CIPHER_CTX_new();
    int n = 0;
    const bool ok = context && EVP_DecryptInit_ex(context, EVP_aes_128_ecb(), nullptr, key->bytes, nullptr) == 1 &&
                    EVP_CIPHER_CTX_set_padding(context, 0) == 1 &&
                    EVP_DecryptUpdate(context, out, &n, in, static_cast<int>(size)) == 1;
    EVP_CIPHER_CTX_free(context);
    *written = static_cast<ULONG>(n);
    return ok ? 0 : -1;
}
