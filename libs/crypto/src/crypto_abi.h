#pragma once

// Own minimal declarations of the OpenSSL 3 libcrypto functions we call (ADR-0342, ADR-0028
// pattern). Private to libs/crypto; no OpenSSL header is used. Written from the OpenSSL 3.0 manual
// pages (Apache-2.0 documentation, read only): EVP_EncryptInit(3) (EVP_CIPHER_CTX_new / _free,
// EVP_EncryptInit_ex, EVP_EncryptUpdate, EVP_EncryptFinal_ex, EVP_DecryptInit_ex,
// EVP_DecryptUpdate, EVP_DecryptFinal_ex, EVP_CIPHER_CTX_ctrl, "CCM Mode" and "GCM and OCB
// Modes" sections), EVP_aes_128_ccm(3), EVP_aes_256_gcm(3), OpenSSL_version_num(3). Control
// values from the same pages / evp.h documentation: EVP_CTRL_AEAD_SET_IVLEN 0x9,
// EVP_CTRL_AEAD_GET_TAG 0x10, EVP_CTRL_AEAD_SET_TAG 0x11 (the GCM_ names are aliases of them).
// All functions use the platform's default C calling convention.

namespace hwio::crypto::abi {

struct CipherCtx; // EVP_CIPHER_CTX (opaque)
struct Cipher;    // EVP_CIPHER (opaque)
struct Engine;    // ENGINE (opaque, always nullptr)

inline constexpr int ctrlAeadSetIvLength = 0x9;
inline constexpr int ctrlAeadGetTag = 0x10;
inline constexpr int ctrlAeadSetTag = 0x11;

// OpenSSL_version_num() returns unsigned long (32 bits on Windows); read through this type.
// NOLINTNEXTLINE(google-runtime-int): the libcrypto ABI type
using VersionNumber = unsigned long;

using VersionNumFn = VersionNumber (*)();
using CtxNewFn = CipherCtx* (*)();
using CtxFreeFn = void (*)(CipherCtx*);
using Aes128CcmFn = const Cipher* (*)();
using Aes256GcmFn = const Cipher* (*)(); // plan 0068 (ADR-0464)
using InitExFn = int (*)(CipherCtx*, const Cipher*, Engine*, const unsigned char* key,
                         const unsigned char* iv);
using CtxCtrlFn = int (*)(CipherCtx*, int type, int arg, void* ptr);
using UpdateFn = int (*)(CipherCtx*, unsigned char* out, int* outLength, const unsigned char* in,
                         int inLength);
using FinalExFn = int (*)(CipherCtx*, unsigned char* out, int* outLength);

struct Functions {
    VersionNumFn versionNum = nullptr;
    CtxNewFn ctxNew = nullptr;
    CtxFreeFn ctxFree = nullptr;
    Aes128CcmFn aes128Ccm = nullptr;
    InitExFn encryptInitEx = nullptr;
    InitExFn decryptInitEx = nullptr;
    CtxCtrlFn ctxCtrl = nullptr;
    UpdateFn encryptUpdate = nullptr;
    UpdateFn decryptUpdate = nullptr;
    FinalExFn encryptFinalEx = nullptr;
    // Plan 0068 (ADR-0464): AES-256-GCM; the GCM tag is verified in EVP_DecryptFinal_ex.
    Aes256GcmFn aes256Gcm = nullptr;
    FinalExFn decryptFinalEx = nullptr;
};

} // namespace hwio::crypto::abi
