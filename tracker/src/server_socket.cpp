#include "server_socket.h"

#include <iostream>
#include <cstring>        

#include <sys/socket.h>   
#include <netinet/in.h>   
#include <arpa/inet.h>    

int create_server_socket(const std::string& ip, int port) {

    // --- 1. Create the socket ---

    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        std::cerr << "[ERROR] socket() failed: " << strerror(errno) << std::endl;
        return -1;
    }

    // --- 2. Set SO_REUSEADDR ---
    int opt = 1;
    if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        std::cerr << "[ERROR] setsockopt() failed: " << strerror(errno) << std::endl;
        return -1;
    }

    // --- 3. Fill in the address struct ---
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;  
    server_addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &server_addr.sin_addr) <= 0) {
        std::cerr << "[ERROR] Invalid IP address: " << ip << std::endl;
        return -1;
    }

    // --- 4. Bind the socket to our IP:port ---
    if (bind(sockfd, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        std::cerr << "[ERROR] bind() failed on "
                  << ip << ":" << port
                  << " -> " << strerror(errno) << std::endl;
        return -1;
    }

    // --- 5. Start listening ---
    if (listen(sockfd, 10) < 0) {
        std::cerr << "[ERROR] listen() failed: " << strerror(errno) << std::endl;
        return -1;
    }

    std::cout << "[INFO] Tracker listening on " << ip << ":" << port << std::endl;

    return sockfd;
}