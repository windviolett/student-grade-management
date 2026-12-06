#include "password_hasher.hpp"
#include <algorithm>
#include <array>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

namespace sgm { namespace foundation {
namespace {

const char algorithm[] = "PBKDF2-HMAC-SHA256";
const std::uint32_t iterations = 600000;
const std::size_t saltSize = 16;
const std::size_t digestSize = 32;
typedef std::array<unsigned char, saltSize> Salt;
typedef std::array<unsigned char, digestSize> Digest;

bool randomBytes(unsigned char* buffer, std::size_t size) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr, buffer, static_cast<ULONG>(size),
                          BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    return RAND_bytes(buffer, static_cast<int>(size)) == 1;
#endif
}

bool derive(const std::string& password, Salt& salt, std::uint32_t workFactor, Digest& digest) {
#ifdef _WIN32
    // The bundled MinGW import library predates this export. Resolve it from
    // the same bcrypt.dll that supplies the other CNG functions.
    const HMODULE bcrypt = GetModuleHandleW(L"bcrypt.dll");
    if (!bcrypt) return false;
    const auto pbkdf2 = reinterpret_cast<decltype(&BCryptDeriveKeyPBKDF2)>(
        GetProcAddress(bcrypt, "BCryptDeriveKeyPBKDF2"));
    if (!pbkdf2) return false;
    BCRYPT_ALG_HANDLE provider = nullptr;
    if (BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, nullptr,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
        return false;
    // CNG's non-const password pointer is an input parameter.
    auto* bytes = reinterpret_cast<unsigned char*>(const_cast<char*>(password.data()));
    const NTSTATUS result = pbkdf2(provider, bytes, static_cast<ULONG>(password.size()),
        salt.data(), static_cast<ULONG>(salt.size()), workFactor,
        digest.data(), static_cast<ULONG>(digest.size()), 0);
    BCryptCloseAlgorithmProvider(provider, 0);
    return result == 0;
#else
    return PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()),
        salt.data(), static_cast<int>(salt.size()), static_cast<int>(workFactor),
        EVP_sha256(), static_cast<int>(digest.size()), digest.data()) == 1;
#endif
}

bool equalDigests(const Digest& first, const Digest& second) {
#ifdef _WIN32
    volatile unsigned difference = 0;
    for (std::size_t i = 0; i < first.size(); ++i)
        difference |= first[i] ^ second[i];
    return difference == 0;
#else
    return CRYPTO_memcmp(first.data(), second.data(), first.size()) == 0;
#endif
}

std::string hex(const unsigned char* bytes, std::size_t size) {
    const char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        text += digits[bytes[i] >> 4];
        text += digits[bytes[i] & 0xf];
    }
    return text;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool validHex(const std::string& text, std::size_t size) {
    return text.size() == size * 2 &&
        std::all_of(text.begin(), text.end(), [](char c) { return hexDigit(c) >= 0; });
}

template <std::size_t Size>
void decodeHex(const std::string& text, std::array<unsigned char, Size>& bytes) {
    for (std::size_t i = 0; i < Size; ++i)
        bytes[i] = static_cast<unsigned char>(hexDigit(text[2 * i]) * 16 + hexDigit(text[2 * i + 1]));
}

} // namespace

bool validPassword(const std::string& password) {
    return password.size() >= 8 && password.size() <= 64 &&
        std::none_of(password.begin(), password.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}

bool validPasswordRecord(const PasswordRecord& record) {
    // Also bound the cost of verifying an imported or restored password record.
    return record.algorithm == algorithm && record.workFactor >= iterations &&
        record.workFactor <= 2000000 &&
        validHex(record.salt, saltSize) && validHex(record.digest, digestSize);
}

Result<std::string> secureRandomHex(std::size_t bytes) {
    Digest buffer;
    if (!bytes || bytes > buffer.size())
        return Result<std::string>::failure(ErrorCode::InvalidArgument, "invalid random value size");
    if (!randomBytes(buffer.data(), bytes))
        return Result<std::string>::failure(ErrorCode::IoError, "secure random generator failed");
    return Result<std::string>::success(hex(buffer.data(), bytes));
}

Result<PasswordRecord> PasswordHasher::hash(const std::string& password) const {
    if (!validPassword(password))
        return Result<PasswordRecord>::failure(ErrorCode::InvalidArgument,
            "password must contain 8 to 64 bytes without control characters");
    Salt salt;
    Digest digest;
    if (!randomBytes(salt.data(), salt.size()) || !derive(password, salt, iterations, digest))
        return Result<PasswordRecord>::failure(ErrorCode::IoError, "password derivation failed");
    PasswordRecord record;
    record.algorithm = algorithm;
    record.workFactor = iterations;
    record.salt = hex(salt.data(), salt.size());
    record.digest = hex(digest.data(), digest.size());
    return Result<PasswordRecord>::success(std::move(record));
}

Result<bool> PasswordHasher::verify(const std::string& password, const PasswordRecord& stored) const {
    if (!validPasswordRecord(stored))
        return Result<bool>::failure(ErrorCode::FormatError, "invalid password record");
    if (!validPassword(password)) return Result<bool>::success(false);
    Salt salt;
    Digest expected, actual;
    decodeHex(stored.salt, salt);
    decodeHex(stored.digest, expected);
    if (!derive(password, salt, stored.workFactor, actual))
        return Result<bool>::failure(ErrorCode::IoError, "password verification failed");
    return Result<bool>::success(equalDigests(actual, expected));
}

} }
