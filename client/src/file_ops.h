#ifndef FILE_OPS_H
#define FILE_OPS_H

#include <string>
#include <vector>

// Holds everything the tracker needs to know about a file
struct FileMetadata {
    std::string file_name;
    long long   file_size;          // total bytes
    std::string file_hash;          // SHA1 of entire file
    std::vector<std::string> piece_hashes;  // SHA1 of each 512KB piece
    int piece_count;
};

// Reads a file from disk, computes SHA1 of each 512KB piece
// and SHA1 of the whole file.
// Returns true on success, fills 'meta' by reference.
// On failure (file not found, read error), returns false.
bool compute_file_metadata(const std::string& file_path,
                           FileMetadata& meta);

#endif