#include "file_ops.h"
#include "sha1.h"

#include <iostream>
#include <fstream>    // std::ifstream
#include <vector>
#include <cstring>

// POSIX headers for file size (stat)
// We use stat() instead of std::filesystem (banned by assignment)
#include <sys/stat.h>  // stat(), struct stat

// 512KB piece size — exactly as specified in the PDF
static const long long PIECE_SIZE = 512LL * 1024;  // 524288 bytes

bool compute_file_metadata(const std::string& file_path,
                           FileMetadata& meta) {

    // --- Get file size using stat() ---
    // stat() fills a struct with file metadata: size, permissions, timestamps etc.
    // It does NOT read the file contents — just the filesystem metadata.
    // This is a POSIX system call, not a library function — allowed by the assignment.
    struct stat st;
    if (stat(file_path.c_str(), &st) != 0) {
        std::cerr << "[ERROR] Cannot stat file: " << file_path
                  << " -> " << strerror(errno) << std::endl;
        return false;
    }

    // st.st_size is the file size in bytes (type: off_t, usually 64-bit)
    meta.file_size = (long long)st.st_size;

    if (meta.file_size == 0) {
        std::cerr << "[ERROR] File is empty: " << file_path << std::endl;
        return false;
    }

    // Extract just the filename from the full path
    // e.g. "/home/user/docs/test.txt" -> "test.txt"
    size_t slash = file_path.rfind('/');   // rfind = search from right
    if (slash == std::string::npos)
        meta.file_name = file_path;        // no slash = already just a name
    else
        meta.file_name = file_path.substr(slash + 1);

    // --- Open file for reading in binary mode ---
    // 'binary' mode is critical: without it, on some systems '\n' gets
    // translated, which would corrupt the hash of binary files (images, executables)
    std::ifstream file(file_path, std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "[ERROR] Cannot open file: " << file_path << std::endl;
        return false;
    }

    // --- Read file in 512KB pieces ---
    // We need two things simultaneously:
    //   1. Hash each piece individually (for piece-level integrity)
    //   2. Hash the entire file (for whole-file integrity)
    //
    // Strategy: accumulate all bytes for the whole-file hash,
    //           hash each piece as we read it.

    std::vector<unsigned char> whole_file;
    whole_file.reserve(meta.file_size);  // pre-allocate to avoid reallocations

    // Buffer for one piece (512KB)
    std::vector<unsigned char> piece_buf(PIECE_SIZE);
    meta.piece_hashes.clear();
    meta.piece_count = 0;

    long long bytes_remaining = meta.file_size;

    std::cout << "[FILE] Hashing: " << meta.file_name
              << " (" << meta.file_size << " bytes)" << std::endl;

    while (bytes_remaining > 0) {
        // How many bytes to read this iteration?
        // Either a full piece or whatever remains (last piece may be smaller)
        long long to_read = std::min(bytes_remaining, PIECE_SIZE);

        // file.read() reads exactly 'to_read' bytes into piece_buf
        // gcount() tells us how many bytes were actually read
        file.read(reinterpret_cast<char*>(piece_buf.data()), to_read);
        long long actually_read = file.gcount();

        if (actually_read <= 0) {
            std::cerr << "[ERROR] File read failed" << std::endl;
            return false;
        }

        // Hash this piece
        std::string piece_hash = sha1(piece_buf.data(), actually_read);
        meta.piece_hashes.push_back(piece_hash);
        meta.piece_count++;

        // Accumulate bytes for whole-file hash
        whole_file.insert(whole_file.end(),
                          piece_buf.begin(),
                          piece_buf.begin() + actually_read);

        bytes_remaining -= actually_read;

        std::cout << "[FILE] Piece " << meta.piece_count
                  << " hash: " << piece_hash << std::endl;
    }

    // Hash the entire file
    meta.file_hash = sha1(whole_file.data(), whole_file.size());

    std::cout << "[FILE] File hash: " << meta.file_hash << std::endl;
    std::cout << "[FILE] Total pieces: " << meta.piece_count << std::endl;

    return true;
}