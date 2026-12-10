#include "client_handler.h"
#include "globals.h"
#include "auth.h"
#include "group_manager.h"
#include "file_manager.h"
#include "sync.h"

#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <mutex>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>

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

static void send_response(int client_fd, const std::string& message) {
    std::string r = message + "\n";
    send(client_fd, r.c_str(), r.size(), 0);
}

// ── Process one command line, return false if client disconnected ──
static bool process_command(int client_fd, const std::string& line) {
    std::istringstream iss(line);
    std::string command;
    iss >> command;

    std::cout << "[CMD] fd=" << client_fd << " : " << line << std::endl;

    // ---- Auth commands ----
    if (command == "create_user") {
        std::string uid, pwd;
        if (!(iss >> uid >> pwd))
            send_response(client_fd,
                "[ERROR] Usage: create_user <user_id> <password>");
        else {
            handle_create_user(client_fd, uid, pwd);
            // Sync new user to peer tracker
            sync_to_peer("SYNC_USER " + uid + " " + pwd);
        }

    } else if (command == "login") {
        std::string uid, pwd;
        if (!(iss >> uid >> pwd))
            send_response(client_fd,
                "[ERROR] Usage: login <user_id> <password>");
        else
            handle_login(client_fd, uid, pwd);
            // login NOT synced — sessions are local to each tracker

    } else if (command == "logout") {
        handle_logout(client_fd);

    // ---- Group commands ----
    } else if (command == "create_group") {
        std::string gid;
        if (!(iss >> gid))
            send_response(client_fd,
                "[ERROR] Usage: create_group <group_id>");
        else {
            handle_create_group(client_fd, gid);
            // Get owner_id for sync message
            std::string uid;
            {
                std::lock_guard<std::mutex> lock(g_sessions_mutex);
                if (g_sessions.count(client_fd))
                    uid = g_sessions[client_fd];
            }
            if (!uid.empty())
                sync_to_peer("SYNC_GROUP " + gid + " " + uid);
        }

    } else if (command == "join_group") {
        std::string gid;
        if (!(iss >> gid))
            send_response(client_fd,
                "[ERROR] Usage: join_group <group_id>");
        else {
            handle_join_group(client_fd, gid);
            std::string uid;
            {
                std::lock_guard<std::mutex> lock(g_sessions_mutex);
                if (g_sessions.count(client_fd))
                    uid = g_sessions[client_fd];
            }
            if (!uid.empty())
                sync_to_peer("SYNC_JOIN_REQUEST " + gid + " " + uid);
        }

    } else if (command == "leave_group") {
        std::string gid;
        if (!(iss >> gid))
            send_response(client_fd,
                "[ERROR] Usage: leave_group <group_id>");
        else
            handle_leave_group(client_fd, gid);

    } else if (command == "list_groups") {
        handle_list_groups(client_fd);

    } else if (command == "list_requests") {
        std::string gid;
        if (!(iss >> gid))
            send_response(client_fd,
                "[ERROR] Usage: list_requests <group_id>");
        else
            handle_list_requests(client_fd, gid);

    } else if (command == "accept_request") {
        std::string gid, uid;
        if (!(iss >> gid >> uid))
            send_response(client_fd,
                "[ERROR] Usage: accept_request <group_id> <user_id>");
        else {
            handle_accept_request(client_fd, gid, uid);
            // Sync member addition to peer
            sync_to_peer("SYNC_MEMBER " + gid + " " + uid);
        }

    // ---- File commands ----
    } else if (command == "upload_file") {
        std::string group_id, file_name, file_hash, seeder_ip;
        long long file_size;
        int piece_count, seeder_port;

        if (!(iss >> group_id >> file_name >> file_size
                  >> file_hash >> piece_count)) {
            send_response(client_fd,
                "[ERROR] Usage: upload_file <group_id> <file_name> "
                "<file_size> <file_hash> <piece_count> "
                "<piece_hashes...> <seeder_ip> <seeder_port>");
        } else {
            std::vector<std::string> piece_hashes;
            bool parse_ok = true;

            for (int i = 0; i < piece_count; i++) {
                std::string ph;
                if (!(iss >> ph)) {
                    send_response(client_fd,
                        "[ERROR] Expected " + std::to_string(piece_count)
                        + " piece hashes, got " + std::to_string(i));
                    parse_ok = false;
                    break;
                }
                piece_hashes.push_back(ph);
            }

            if (parse_ok) {
                if (!(iss >> seeder_ip >> seeder_port)) {
                    send_response(client_fd,
                        "[ERROR] Missing seeder_ip and seeder_port");
                } else {
                    handle_upload_file(client_fd, group_id, file_name,
                                       file_size, file_hash,
                                       piece_hashes, seeder_ip, seeder_port);

                    // Sync file registration to peer tracker
                    std::string sync_msg = "SYNC_FILE "
                        + group_id + " " + file_name + " "
                        + std::to_string(file_size) + " "
                        + file_hash + " "
                        + std::to_string(piece_count);
                    for (const auto& ph : piece_hashes)
                        sync_msg += " " + ph;
                    sync_msg += " " + seeder_ip
                              + " " + std::to_string(seeder_port);
                    sync_to_peer(sync_msg);
                }
            }
        }

    } else if (command == "list_files") {
        std::string group_id;
        if (!(iss >> group_id))
            send_response(client_fd,
                "[ERROR] Usage: list_files <group_id>");
        else
            handle_list_files(client_fd, group_id);

    } else if (command == "download_file") {
        std::string group_id, file_name;
        if (!(iss >> group_id >> file_name))
            send_response(client_fd,
                "[ERROR] Usage: download_file <group_id> <file_name>");
        else
            handle_download_file(client_fd, group_id, file_name);

    } else if (command == "stop_share") {
        std::string group_id, file_name, seeder_ip;
        int seeder_port;
        if (!(iss >> group_id >> file_name >> seeder_ip >> seeder_port))
            send_response(client_fd,
                "[ERROR] Usage: stop_share <group_id> <file_name> "
                "<seeder_ip> <seeder_port>");
        else
            handle_stop_share(client_fd, group_id, file_name,
                              seeder_ip, seeder_port);

    } else {
        send_response(client_fd, "[ERROR] Unknown command: " + command);
    }

    return true;
}

// ── Main client handler thread ─────────────────────────────────
void* handle_client(void* arg) {
    int client_fd = *((int*)arg);
    delete (int*)arg;

    std::cout << "[THREAD] Handler started for fd=" << client_fd << std::endl;

    // Read FIRST line — determines connection type
    std::string first_line = read_line(client_fd);
    if (first_line.empty()) {
        close(client_fd);
        return nullptr;
    }

    // ── Tracker sync connection ────────────────────────────────
    if (first_line.rfind("TRACKER_SYNC", 0) == 0) {
        std::cout << "[SYNC] Peer tracker connected (fd="
                  << client_fd << ")" << std::endl;
        while (true) {
            std::string msg = read_line(client_fd);
            if (msg.empty()) {
                std::cout << "[SYNC] Peer sync connection closed" << std::endl;
                break;
            }
            apply_sync_from_peer(msg);
        }
        close(client_fd);
        return nullptr;
    }

    // ── Regular client connection ──────────────────────────────
    // Process first_line as first command (we already consumed it above)
    process_command(client_fd, first_line);

    // Now keep reading subsequent commands
    while (true) {
        std::string line = read_line(client_fd);

        if (line.empty()) {
            std::cout << "[THREAD] Client disconnected (fd="
                      << client_fd << ")" << std::endl;
            // Auto-logout if they didn't logout explicitly
            {
                std::lock_guard<std::mutex> lock(g_sessions_mutex);
                if (g_sessions.count(client_fd)) {
                    std::cout << "[AUTH] Auto-logout: "
                              << g_sessions[client_fd] << std::endl;
                    g_sessions.erase(client_fd);
                }
            }
            break;
        }

        process_command(client_fd, line);
    }

    close(client_fd);
    return nullptr;
}