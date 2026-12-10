#include "auth.h"
#include "globals.h"

#include <iostream>
#include <string>
#include <mutex>
#include <cstring>       
#include <unistd.h>       
#include <sys/socket.h>   

static void send_response(int client_fd, const std::string& message) {

    std::string response = message + "\n";

    ssize_t sent = send(client_fd, response.c_str(), response.size(), 0);
    if (sent < 0) {
        std::cerr << "[ERROR] send() failed: " << strerror(errno) << std::endl;
    }
}


void handle_create_user(int client_fd, const std::string& user_id,
                        const std::string& password) {


    if (user_id.empty() || password.empty()) {
        send_response(client_fd, "[ERROR] user_id and password cannot be empty");
        return;
    }


    std::lock_guard<std::mutex> lock(g_users_mutex);


    if (g_users.count(user_id) > 0) {
        send_response(client_fd, "[ERROR] User already exists: " + user_id);
        return;
    }


    User new_user;
    new_user.user_id = user_id;
    new_user.password = password;
    g_users[user_id] = new_user;

    std::cout << "[AUTH] New user created: " << user_id << std::endl;
    send_response(client_fd, "[SUCCESS] User created: " + user_id);
}


void handle_login(int client_fd, const std::string& user_id,
                  const std::string& password) {

    {
        std::lock_guard<std::mutex> lock(g_sessions_mutex);
        if (g_sessions.count(client_fd) > 0) {
            send_response(client_fd, "[ERROR] Already logged in as: "
                          + g_sessions[client_fd]);
            return;
        }
    }


    {
        std::lock_guard<std::mutex> lock(g_users_mutex);

        if (g_users.count(user_id) == 0) {
            send_response(client_fd, "[ERROR] User not found: " + user_id);
            return;
        }

        if (g_users[user_id].password != password) {
            send_response(client_fd, "[ERROR] Incorrect password");
            return;
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_sessions_mutex);
        for (const auto& session : g_sessions) {
            if (session.second == user_id) {
                send_response(client_fd,
                    "[ERROR] User already logged in from another connection");
                return;
            }
        }
        g_sessions[client_fd] = user_id;
    }

    std::cout << "[AUTH] User logged in: " << user_id
              << " (fd=" << client_fd << ")" << std::endl;
    send_response(client_fd, "[SUCCESS] Logged in as: " + user_id);
}

void handle_logout(int client_fd) {

    std::lock_guard<std::mutex> lock(g_sessions_mutex);

    if (g_sessions.count(client_fd) == 0) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    std::string user_id = g_sessions[client_fd];
    g_sessions.erase(client_fd);  

    std::cout << "[AUTH] User logged out: " << user_id
              << " (fd=" << client_fd << ")" << std::endl;
    send_response(client_fd, "[SUCCESS] Logged out");
}