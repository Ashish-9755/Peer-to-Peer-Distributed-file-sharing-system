#include "tracker_connection.h"

#include <iostream>
#include <string>
#include <cstring>        // strerror
#include <unistd.h>       // close()
#include <sys/socket.h>   // socket(), connect(), send(), recv()
#include <netinet/in.h>   // struct sockaddr_in, htons()
#include <arpa/inet.h>    // inet_pton()

// =============================================================
// connect_to_tracker
//
// This is the CLIENT side of the socket connection.
// Compare with server_socket.cpp in tracker:
//   Server: socket() -> bind() -> listen() -> accept()
//   Client: socket() ->                    -> connect()
// Client skips bind (OS picks an ephemeral port automatically)
// and connect() replaces listen()+accept() with one call.
// =============================================================
int connect_to_tracker(const std::string& ip, int port) {

    // Create socket — same as server side
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        std::cerr << "[ERROR] socket() failed: " << strerror(errno) << std::endl;
        return -1;
    }

    // Fill in the SERVER's address (where we want to connect TO)
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port   = htons(port);

    if (inet_pton(AF_INET, ip.c_str(), &server_addr.sin_addr) <= 0) {
        std::cerr << "[ERROR] Invalid tracker IP: " << ip << std::endl;
        close(sockfd);
        return -1;
    }

    // connect() does the TCP handshake with the server.
    // It blocks until the connection is established or fails.
    // Unlike the server, we don't bind first — the OS automatically
    // assigns us a random available port (ephemeral port) for our side.
    if (connect(sockfd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        std::cerr << "[ERROR] connect() failed to "
                  << ip << ":" << port
                  << " -> " << strerror(errno) << std::endl;
        close(sockfd);
        return -1;
    }

    std::cout << "[INFO] Connected to tracker at "
              << ip << ":" << port << std::endl;
    return sockfd;
}

// =============================================================
// send_to_tracker
// Sends a command string + newline to the tracker.
// =============================================================
bool send_to_tracker(int tracker_fd, const std::string& message) {
    std::string line = message + "\n";

    // send() may not send all bytes in one call on a slow/busy network,
    // so we loop until all bytes are sent.
    // 'total_sent' tracks how many bytes we've sent so far.
    size_t total_sent = 0;
    while (total_sent < line.size()) {
        ssize_t sent = send(tracker_fd,
                            line.c_str() + total_sent,   // start from unsent part
                            line.size()  - total_sent,   // remaining bytes
                            0);
        if (sent <= 0) {
            std::cerr << "[ERROR] send() to tracker failed: "
                      << strerror(errno) << std::endl;
            return false;
        }
        total_sent += sent;
    }
    return true;
}

// =============================================================
// recv_from_tracker
// Reads exactly one line (up to '\n') from the tracker.
// =============================================================
std::string recv_from_tracker(int tracker_fd) {
    std::string line;
    char ch;

    while (true) {
        ssize_t n = recv(tracker_fd, &ch, 1, 0);

        if (n <= 0) {
            // 0 = tracker closed connection, <0 = error
            return "";
        }

        if (ch == '\n') break;
        if (ch == '\r') continue;  // handle Windows line endings

        line += ch;
    }

    return line;
}

// =============================================================
// recv_multiline
// Some tracker responses span multiple lines (list_groups,
// list_files, download_file). They all end with "[END]".
// We keep reading lines until we see that sentinel.
// =============================================================
std::string recv_multiline(int tracker_fd) {
    std::string full_response;

    while (true) {
        std::string line = recv_from_tracker(tracker_fd);

        if (line.empty()) {
            // Connection closed before we got [END]
            break;
        }

        if (line == "[END]") {
            break;  // done
        }

        full_response += line + "\n";
    }

    return full_response;
}