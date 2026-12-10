#include "file_manager.h"
#include "globals.h"

#include <iostream>
#include <string>
#include <vector>
#include <mutex>
#include <sys/socket.h>


static void send_response(int client_fd, const std::string& msg) {
    std::string r = msg + "\n";
    send(client_fd, r.c_str(), r.size(), 0);
}


static std::string get_logged_in_user(int client_fd) {
    std::lock_guard<std::mutex> lock(g_sessions_mutex);
    if (g_sessions.count(client_fd) == 0) return "";
    return g_sessions[client_fd];
}


void handle_upload_file(int client_fd,
                        const std::string& group_id,
                        const std::string& file_name,
                        long long file_size,
                        const std::string& file_hash,
                        const std::vector<std::string>& piece_hashes,
                        const std::string& seeder_ip,
                        int seeder_port) {


    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    
    {
        std::lock_guard<std::mutex> lock(g_groups_mutex);

        if (g_groups.count(group_id) == 0) {
            send_response(client_fd, "[ERROR] Group not found: " + group_id);
            return;
        }

        Group& g = g_groups[group_id];
        if (g.members.count(user_id) == 0) {
            send_response(client_fd,
                "[ERROR] You are not a member of group: " + group_id);
            return;
        }
    }


    const long long PIECE_SIZE = 512LL * 1024;
    long long expected_pieces = (file_size + PIECE_SIZE - 1) / PIECE_SIZE;



    if ((long long)piece_hashes.size() != expected_pieces) {
        send_response(client_fd,
            "[ERROR] piece_count mismatch. Expected: "
            + std::to_string(expected_pieces)
            + " Got: " + std::to_string(piece_hashes.size()));
        return;
    }


    {
        std::lock_guard<std::mutex> lock(g_files_mutex);



        FileInfo& fi = g_files[group_id][file_name];

        if (fi.file_name.empty()) {

            fi.file_name    = file_name;
            fi.file_size    = file_size;
            fi.file_hash    = file_hash;
            fi.piece_hashes = piece_hashes;

            std::cout << "[FILE] New file registered: "
                      << file_name << " in group " << group_id
                      << " (" << file_size << " bytes, "
                      << piece_hashes.size() << " pieces)" << std::endl;
        } else {

            std::cout << "[FILE] Additional seeder for: "
                      << file_name << " in " << group_id << std::endl;
        }


        bool already_seeding = false;
        for (const auto& p : fi.seeders) {
            if (p.ip == seeder_ip && p.port == seeder_port) {
                already_seeding = true;
                break;
            }
        }

        if (!already_seeding) {
            PeerInfo pi;
            pi.ip   = seeder_ip;
            pi.port = seeder_port;
            fi.seeders.push_back(pi);
        }
    }

    send_response(client_fd,
        "[SUCCESS] File registered: " + file_name + " in group " + group_id);
}



void handle_list_files(int client_fd, const std::string& group_id) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }


    {
        std::lock_guard<std::mutex> lock(g_groups_mutex);

        if (g_groups.count(group_id) == 0) {
            send_response(client_fd, "[ERROR] Group not found: " + group_id);
            return;
        }

        if (g_groups[group_id].members.count(user_id) == 0) {
            send_response(client_fd,
                "[ERROR] You are not a member of group: " + group_id);
            return;
        }
    }


    {
        std::lock_guard<std::mutex> lock(g_files_mutex);

        if (g_files.count(group_id) == 0 || g_files[group_id].empty()) {
            send_response(client_fd,
                "[SUCCESS] No files in group: " + group_id);
            return;
        }

        std::string response = "[SUCCESS] Files in " + group_id + ":\n";

        for (const auto& pair : g_files[group_id]) {
            const FileInfo& fi = pair.second;
            response += "  " + fi.file_name
                     + " | size: "    + std::to_string(fi.file_size) + " bytes"
                     + " | pieces: "  + std::to_string(fi.piece_hashes.size())
                     + " | seeders: " + std::to_string(fi.seeders.size())
                     + "\n";
        }
        response += "[END]\n";

        send(client_fd, response.c_str(), response.size(), 0);
    }
}

// =============================================================
// handle_download_file
//
// Tracker responds with full file metadata + seeder list.
// The client uses this to:
//   1. Know how many pieces to download and their expected hashes
//   2. Know which peers (IP:port) to connect to for actual data
//
// Response format (one line per field, [END] terminates):
//   [SUCCESS] download_info
//   FILE_NAME <name>
//   FILE_SIZE <bytes>
//   FILE_HASH <sha1>
//   PIECE_COUNT <n>
//   PIECE_HASHES <hash0> <hash1> ... <hashn>
//   SEEDER_COUNT <m>
//   SEEDER <ip> <port>    <- one line per seeder
//   ...
//   [END]
// =============================================================
void handle_download_file(int client_fd,
                          const std::string& group_id,
                          const std::string& file_name) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    // Check group membership
    {
        std::lock_guard<std::mutex> lock(g_groups_mutex);

        if (g_groups.count(group_id) == 0) {
            send_response(client_fd, "[ERROR] Group not found: " + group_id);
            return;
        }

        if (g_groups[group_id].members.count(user_id) == 0) {
            send_response(client_fd,
                "[ERROR] You are not a member of group: " + group_id);
            return;
        }
    }

    // Look up file metadata and seeder list
    {
        std::lock_guard<std::mutex> lock(g_files_mutex);

        if (g_files.count(group_id) == 0 ||
            g_files[group_id].count(file_name) == 0) {
            send_response(client_fd,
                "[ERROR] File not found: " + file_name
                + " in group " + group_id);
            return;
        }

        const FileInfo& fi = g_files[group_id][file_name];

        // No point starting a download with zero seeders
        if (fi.seeders.empty()) {
            send_response(client_fd,
                "[ERROR] No seeders available for: " + file_name);
            return;
        }

        // Build the response — all metadata the client needs
        std::string response = "[SUCCESS] download_info\n";

        response += "FILE_NAME " + fi.file_name + "\n";
        response += "FILE_SIZE " + std::to_string(fi.file_size) + "\n";
        response += "FILE_HASH " + fi.file_hash + "\n";
        response += "PIECE_COUNT " + std::to_string(fi.piece_hashes.size()) + "\n";

        // All piece hashes on one line, space-separated
        response += "PIECE_HASHES";
        for (const auto& ph : fi.piece_hashes) {
            response += " " + ph;
        }
        response += "\n";

        response += "SEEDER_COUNT " + std::to_string(fi.seeders.size()) + "\n";

        // One line per seeder
        for (const auto& s : fi.seeders) {
            response += "SEEDER " + s.ip + " " + std::to_string(s.port) + "\n";
        }

        response += "[END]\n";

        send(client_fd, response.c_str(), response.size(), 0);

        std::cout << "[FILE] Download info sent for: " << file_name
                  << " to user: " << user_id
                  << " (" << fi.seeders.size() << " seeders)" << std::endl;
    }
}

// =============================================================
// handle_stop_share
//
// Removes the calling client (identified by their IP:port)
// from the seeder list of a specific file.
//
// Why IP:port and not just user_id?
// Because the same user could theoretically run two clients,
// and we want to remove the specific one that called stop_share.
// Also the seeder list stores IP:port (not user_id) since that's
// what downloaders need to connect to.
// =============================================================
void handle_stop_share(int client_fd,
                       const std::string& group_id,
                       const std::string& file_name,
                       const std::string& seeder_ip,
                       int seeder_port) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_files_mutex);

        if (g_files.count(group_id) == 0 ||
            g_files[group_id].count(file_name) == 0) {
            send_response(client_fd,
                "[ERROR] File not found: " + file_name
                + " in group " + group_id);
            return;
        }

        FileInfo& fi = g_files[group_id][file_name];

        // Find and remove this specific seeder
        // We use an index-based loop so we can erase by position
        bool removed = false;
        for (size_t i = 0; i < fi.seeders.size(); i++) {
            if (fi.seeders[i].ip   == seeder_ip &&
                fi.seeders[i].port == seeder_port) {
                fi.seeders.erase(fi.seeders.begin() + i);
                removed = true;
                break;
            }
        }

        if (!removed) {
            send_response(client_fd,
                "[ERROR] You are not a registered seeder for: " + file_name);
            return;
        }

        std::cout << "[FILE] Seeder removed: "
                  << seeder_ip << ":" << seeder_port
                  << " from " << file_name
                  << " in " << group_id
                  << " (remaining seeders: "
                  << fi.seeders.size() << ")" << std::endl;
    }

    send_response(client_fd,
        "[SUCCESS] Stopped sharing: " + file_name
        + " in group " + group_id);
}