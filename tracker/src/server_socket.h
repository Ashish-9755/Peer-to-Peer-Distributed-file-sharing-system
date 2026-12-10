#ifndef SERVER_SOCKET_H
#define SERVER_SOCKET_H

#include <string>

int create_server_socket(const std::string& ip, int port);

#endif