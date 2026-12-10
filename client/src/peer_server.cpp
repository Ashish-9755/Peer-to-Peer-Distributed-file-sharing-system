#include "peer_server.h"
#include "file_ops.h"   // PIECE_SIZE

#include <iostream>
#include <string>
#include <sstream>
#include <cstring>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

// We need to know which files we are seeding.
// We keep a simple map: file_name -> full local file path
// This is populated when the user uploads a file.
// Protected by a mutex since multiple threads may read it.
#include <unordered_map>
#include <mutex>

// Global seeding registry — files we are currently sharing
// key: file_name (just the name, not full path)
// value: full absolute path on our local disk
std::unordered_map<std::string, std::string> g_seeding_files;
std::mutex g_seeding_mutex;

// Register a file we're seeding (called from main after upload)
void register_seeding_file(const std::string& file_name,
                           const std::string& file_path) {
    std::lock_guard<std::mutex> lock(g_seeding_mutex);
    g_seeding_files[file_name] = file_path;
    std::cout << "[SEED] Now seeding: " << file_name << std::endl;
}

// Piece size — must match tracker's definition exactly
static const long long PIECE_SIZE = 512LL * 1024;

// ── Helper: send exactly n bytes ──────────────────────────────
// Like send_to_tracker but for raw bytes (not text lines).
// Used to send piece data to a downloader.
static bool send_all(int fd, const char* buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, buf + sent, len - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    return true;
}

// ── Helper: read one line from a peer ─────────────────────────
static std::string read_line_peer(int fd) {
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

// ── Handle one peer's piece request ───────────────────────────
// Runs in its own thread per connected peer.
// Protocol:
//   Peer sends:  "GET_PIECE <file_name> <piece_index>\n"
//   We respond:  "PIECE_SIZE <n>\n" then n raw bytes
//   On error:    "ERROR <message>\n"
static void* handle_peer_request(void* arg) {
    int peer_fd = *((int*)arg);
    delete (int*)arg;

    std::string request = read_line_peer(peer_fd);
    if (request.empty()) {
        close(peer_fd);
        return nullptr;
    }

    std::cout << "[PEER_SERVER] Request: " << request << std::endl;

    std::istringstream iss(request);
    std::string command, file_name;
    int piece_index;

    if (!(iss >> command >> file_name >> piece_index) ||
        command != "GET_PIECE") {
        std::string err = "ERROR Invalid request format\n";
        send(peer_fd, err.c_str(), err.size(), 0);
        close(peer_fd);
        return nullptr;
    }

    // Look up file path in our seeding registry
    std::string file_path;
    {
        std::lock_guard<std::mutex> lock(g_seeding_mutex);
        if (g_seeding_files.count(file_name) == 0) {
            std::string err = "ERROR File not found: " + file_name + "\n";
            send(peer_fd, err.c_str(), err.size(), 0);
            close(peer_fd);
            return nullptr;
        }
        file_path = g_seeding_files[file_name];
    }

    // Open the file and seek to the right piece offset
    // offset = piece_index * 512KB
    FILE* f = fopen(file_path.c_str(), "rb");
    if (!f) {
        std::string err = "ERROR Cannot open file\n";
        send(peer_fd, err.c_str(), err.size(), 0);
        close(peer_fd);
        return nullptr;
    }

    // fseeko() is like fseek() but supports files > 2GB (uses off_t not int)
    // SEEK_SET means offset is from start of file
    long long offset = (long long)piece_index * PIECE_SIZE;
    if (fseeko(f, offset, SEEK_SET) != 0) {
        std::string err = "ERROR Seek failed\n";
        send(peer_fd, err.c_str(), err.size(), 0);
        fclose(f);
        close(peer_fd);
        return nullptr;
    }

    // Read up to PIECE_SIZE bytes (last piece may be smaller)
    std::vector<char> buf(PIECE_SIZE);
    size_t bytes_read = fread(buf.data(), 1, PIECE_SIZE, f);
    fclose(f);

    if (bytes_read == 0) {
        std::string err = "ERROR Piece read failed\n";
        send(peer_fd, err.c_str(), err.size(), 0);
        close(peer_fd);
        return nullptr;
    }

    // Send: header line with piece size, then raw bytes
    std::string header = "PIECE_SIZE " + std::to_string(bytes_read) + "\n";
    send_all(peer_fd, header.c_str(), header.size());
    send_all(peer_fd, buf.data(), bytes_read);

    std::cout << "[PEER_SERVER] Sent piece " << piece_index
              << " of " << file_name
              << " (" << bytes_read << " bytes)" << std::endl;

    close(peer_fd);
    return nullptr;
}

// ── Peer server accept loop ────────────────────────────────────
// Runs in a background thread (started once at client startup).
struct PeerServerArgs {
    int port;
};

static void* peer_server_loop(void* arg) {
    PeerServerArgs* args = (PeerServerArgs*)arg;
    int port = args->port;
    delete args;

    // Create listening socket (same as tracker's server_socket.cpp)
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        std::cerr << "[PEER_SERVER] socket() failed" << std::endl;
        return nullptr;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;  // listen on all interfaces

    if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "[PEER_SERVER] bind() failed on port "
                  << port << ": " << strerror(errno) << std::endl;
        close(server_fd);
        return nullptr;
    }

    listen(server_fd, 10);
    std::cout << "[PEER_SERVER] Listening for peers on port "
              << port << std::endl;

    while (true) {
        struct sockaddr_in peer_addr;
        socklen_t peer_len = sizeof(peer_addr);
        int peer_fd = accept(server_fd,
                             (struct sockaddr*)&peer_addr,
                             &peer_len);
        if (peer_fd < 0) continue;

        // Spawn a thread per peer request
        int* fd_ptr = new int(peer_fd);
        pthread_t t;
        pthread_create(&t, nullptr, handle_peer_request, fd_ptr);
        pthread_detach(t);
    }

    close(server_fd);
    return nullptr;
}

bool start_peer_server(int my_port) {
    PeerServerArgs* args = new PeerServerArgs{my_port};
    pthread_t t;
    if (pthread_create(&t, nullptr, peer_server_loop, args) != 0) {
        std::cerr << "[PEER_SERVER] Failed to start" << std::endl;
        delete args;
        return false;
    }
    pthread_detach(t);
    return true;
}