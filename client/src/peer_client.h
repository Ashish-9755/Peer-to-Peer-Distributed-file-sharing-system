#ifndef PEER_CLIENT_H
#define PEER_CLIENT_H

#include <string>
#include <vector>

// Downloads one piece from a seeder.
// seeder_ip, seeder_port: who to connect to
// file_name: which file we want
// piece_index: which piece (0-based)
// expected_hash: SHA1 we expect — we verify after download
// piece_data: output — filled with the raw bytes of the piece
// Returns true if piece downloaded AND hash verified.
bool download_piece(const std::string& seeder_ip,
                    int seeder_port,
                    const std::string& file_name,
                    int piece_index,
                    const std::string& expected_hash,
                    std::vector<unsigned char>& piece_data);

#endif