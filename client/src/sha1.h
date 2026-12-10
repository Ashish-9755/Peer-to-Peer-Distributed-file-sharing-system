#ifndef SHA1_H
#define SHA1_H

#include <string>
#include <cstdint>   // uint32_t, uint64_t — fixed-width integers

// Computes SHA1 hash of raw bytes.
// data = pointer to the bytes, len = how many bytes
// Returns a 40-character lowercase hex string e.g. "da39a3ee5e6b4b0d3255bfef95601890afd80709"
std::string sha1(const unsigned char* data, size_t len);

// Convenience overload: hash a std::string directly
std::string sha1(const std::string& data);

#endif