#include "peer_client.h"
#include "sha1.h"

#include <iostream>
#include <string>
#include <sstream>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

// ── Receive exactly n bytes from a socket ─────────────────────
// TCP may deliver data in chunks — we loop until we have all n bytes.
// This is critical for binary piece data where partial reads
// would give us a corrupted piece.
static bool recv_all(int fd, char* buf, size_t len) {
    size_t received = 0;
    while (received < len) {
        ssize_t n = recv(fd, buf + received, len - received, 0);
        if (n <= 0) {
            std::cerr << "[PEER_CLIENT] Connection lost mid-transfer" << std::endl;
            return false;
        }
        received += n;
    }
    return true;
}

// ── Read one text line from peer ──────────────────────────────
static std::string read_line(int fd) {
    std::string line;
    char ch;
    while (true) {
        ssize_t n = recv(fd, &ch, 1, 0);
        if (n <= 0) return "";
        if (ch == '\n') break;
        if (ch == '\r') continue;
        line += ch;
    }
    return line;
}

bool download_piece(const std::string& seeder_ip,
                    int seeder_port,
                    const std::string& file_name,
                    int piece_index,
                    const std::string& expected_hash,
                    std::vector<unsigned char>& piece_data) {

    // --- Connect to seeder ---
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) return false;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(seeder_port);

    if (inet_pton(AF_INET, seeder_ip.c_str(), &addr.sin_addr) <= 0) {
        close(sockfd);
        return false;
    }

    if (connect(sockfd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "[PEER_CLIENT] Cannot connect to seeder "
                  << seeder_ip << ":" << seeder_port << std::endl;
        close(sockfd);
        return false;
    }

    // --- Send piece request ---
    // "GET_PIECE <file_name> <piece_index>\n"
    std::string request = "GET_PIECE " + file_name + " "
                        + std::to_string(piece_index) + "\n";
    send(sockfd, request.c_str(), request.size(), 0);

    // --- Read response header ---
    // Expected: "PIECE_SIZE <n>\n"  or  "ERROR <msg>\n"
    std::string header = read_line(sockfd);
    if (header.empty()) {
        std::cerr << "[PEER_CLIENT] No response from seeder" << std::endl;
        close(sockfd);
        return false;
    }

    if (header.rfind("ERROR", 0) == 0) {
        std::cerr << "[PEER_CLIENT] Seeder error: " << header << std::endl;
        close(sockfd);
        return false;
    }

    // Parse piece size from "PIECE_SIZE <n>"
    std::istringstream iss(header);
    std::string tag;
    size_t piece_size;
    if (!(iss >> tag >> piece_size) || tag != "PIECE_SIZE") {
        std::cerr << "[PEER_CLIENT] Bad header: " << header << std::endl;
        close(sockfd);
        return false;
    }

    // --- Receive raw piece bytes ---
    piece_data.resize(piece_size);
    if (!recv_all(sockfd, reinterpret_cast<char*>(piece_data.data()),
                  piece_size)) {
        close(sockfd);
        return false;
    }

    close(sockfd);

    // --- Verify SHA1 hash ---
    // This is the integrity check — if the hash doesn't match,
    // the piece was corrupted in transit (or seeder sent wrong data).
    // We discard it and the caller will retry with a different seeder.
    std::string actual_hash = sha1(piece_data.data(), piece_data.size());
    if (actual_hash != expected_hash) {
        std::cerr << "[PEER_CLIENT] Hash mismatch for piece "
                  << piece_index << "!" << std::endl;
        std::cerr << "  Expected: " << expected_hash << std::endl;
        std::cerr << "  Got:      " << actual_hash << std::endl;
        piece_data.clear();
        return false;
    }

    std::cout << "[PEER_CLIENT] Piece " << piece_index
              << " verified OK (" << piece_size << " bytes)" << std::endl;
    return true;
}