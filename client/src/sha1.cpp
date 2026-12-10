#include "sha1.h"
#include <cstring>
#include <sstream>
#include <iomanip>   // std::hex, std::setw, std::setfill

// ---------------------------------------------------------------
// SHA1 works in these stages:
// 1. Pre-processing: pad the message to a multiple of 512 bits
// 2. Break into 512-bit (64-byte) chunks
// 3. For each chunk: run 80 rounds of bit mixing
// 4. Produce a 160-bit (20-byte) digest → format as 40 hex chars
// ---------------------------------------------------------------

// Rotate left: circular shift of a 32-bit integer by n positions
// e.g. rotl(0b11000000...00000001, 1) = 0b10000000...00000011
// This is a core operation in SHA1's mixing rounds
static uint32_t rotl(uint32_t value, int shift) {
    return (value << shift) | (value >> (32 - shift));
}

std::string sha1(const unsigned char* data, size_t len) {

    // --- Initial hash values (first 32 bits of fractional parts of sqrt of primes) ---
    // These are constants defined in the SHA1 spec (RFC 3174)
    uint32_t h0 = 0x67452301;
    uint32_t h1 = 0xEFCDAB89;
    uint32_t h2 = 0x98BADCFE;
    uint32_t h3 = 0x10325476;
    uint32_t h4 = 0xC3D2E1F0;

    // --- Pre-processing: pad the message ---
    // SHA1 requires the message length (in bits) to be ≡ 448 (mod 512)
    // i.e. 64 bits short of a 512-bit boundary (those 64 bits store the original length)
    //
    // Padding:
    //   1. Append a single '1' bit (0x80 byte)
    //   2. Append '0' bits until length ≡ 448 mod 512
    //   3. Append original message length as a 64-bit big-endian integer

    // Calculate padded message length in bytes
    // +1 for the 0x80 byte, +8 for the 64-bit length field
    size_t padded_len = len + 1 + 8;
    // Round up to next multiple of 64 bytes (512 bits)
    if (padded_len % 64 != 0)
        padded_len += 64 - (padded_len % 64);

    // Allocate and zero-fill the padded message buffer
    unsigned char* msg = new unsigned char[padded_len]();
    memcpy(msg, data, len);      // copy original data
    msg[len] = 0x80;              // append the '1' bit as 0x80

    // Append original length in BITS as big-endian 64-bit integer
    // at the last 8 bytes of the padded message
    uint64_t bit_len = (uint64_t)len * 8;
    for (int i = 0; i < 8; i++) {
        // >> (56 - i*8) shifts the relevant byte to the lowest position
        // & 0xFF masks off everything but the lowest byte
        msg[padded_len - 8 + i] = (bit_len >> (56 - i * 8)) & 0xFF;
    }

    // --- Process each 64-byte (512-bit) chunk ---
    for (size_t chunk = 0; chunk < padded_len; chunk += 64) {

        // Expand chunk into 80 32-bit words
        uint32_t w[80];

        // First 16 words: read directly from the chunk (big-endian)
        for (int i = 0; i < 16; i++) {
            w[i] = ((uint32_t)msg[chunk + i*4]     << 24) |
                   ((uint32_t)msg[chunk + i*4 + 1] << 16) |
                   ((uint32_t)msg[chunk + i*4 + 2] <<  8) |
                   ((uint32_t)msg[chunk + i*4 + 3]);
        }

        // Words 16-79: derived from earlier words via XOR + rotate
        // This is SHA1's "message schedule" — it spreads the input bits
        // throughout all 80 rounds of mixing
        for (int i = 16; i < 80; i++) {
            w[i] = rotl(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
        }

        // Initialize working variables from current hash values
        uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;

        // --- 80 rounds of mixing ---
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;

            // SHA1 uses 4 different functions and constants
            // across 4 groups of 20 rounds each
            if (i < 20) {
                // Ch (choose): for each bit, pick from c or d based on b
                f = (b & c) | ((~b) & d);
                k = 0x5A827999;
            } else if (i < 40) {
                // Parity XOR
                f = b ^ c ^ d;
                k = 0x6ED9EBA1;
            } else if (i < 60) {
                // Maj (majority): bit is 1 if at least 2 of b,c,d are 1
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDC;
            } else {
                // Parity XOR again
                f = b ^ c ^ d;
                k = 0xCA62C1D6;
            }

            // Mix everything together into a temporary value
            uint32_t temp = rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl(b, 30);
            b = a;
            a = temp;
        }

        // Add the compressed chunk to the current hash values
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }

    delete[] msg;

    // --- Format the 20-byte digest as a 40-character hex string ---
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    // Each uint32_t is 4 bytes = 8 hex chars; setw(8) ensures leading zeros
    oss << std::setw(8) << h0
        << std::setw(8) << h1
        << std::setw(8) << h2
        << std::setw(8) << h3
        << std::setw(8) << h4;

    return oss.str();
}

// Convenience: hash a std::string
std::string sha1(const std::string& data) {
    return sha1(reinterpret_cast<const unsigned char*>(data.c_str()),
                data.size());
}