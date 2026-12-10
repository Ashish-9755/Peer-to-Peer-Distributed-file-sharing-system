#include <iostream>
#include <string>
#include <sstream>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "tracker_connection.h"
#include "file_ops.h"
#include "peer_server.h"
#include "download_manager.h"

// ── Argument parser for <IP>:<PORT> ───────────────────────────
bool parse_tracker_arg(const std::string& arg,
                       std::string& ip, int& port) {
    size_t colon = arg.find(':');
    if (colon == std::string::npos) {
        std::cerr << "[ERROR] Tracker argument must be IP:PORT, got: "
                  << arg << std::endl;
        return false;
    }
    ip = arg.substr(0, colon);
    std::string port_str = arg.substr(colon + 1);
    port = std::atoi(port_str.c_str());
    if (port <= 0 || port > 65535) {
        std::cerr << "[ERROR] Invalid port: " << port_str << std::endl;
        return false;
    }
    return true;
}

void print_usage(const char* prog) {
    std::cerr << "Usage: " << prog
              << " <tracker_IP>:<tracker_PORT> <tracker_info_file> <my_port>"
              << std::endl;
    std::cerr << "Example: ./client 127.0.0.1:9001 ../tracker_info.txt 8001"
              << std::endl;
}

// ── Full command loop ──────────────────────────────────────────
void command_loop(int tracker_fd, int my_port) {

    std::cout << "Connected. Type commands (quit to exit):" << std::endl;
    std::cout << "> " << std::flush;

    std::string line;

    while (std::getline(std::cin, line)) {

        if (line.empty()) {
            std::cout << "> " << std::flush;
            continue;
        }

        std::istringstream iss(line);
        std::string command;
        iss >> command;

        // ── quit ──────────────────────────────────────────────
        if (command == "quit") {
            std::cout << "[INFO] Disconnecting..." << std::endl;
            break;

        // ── upload_file ───────────────────────────────────────
        // Intercept locally: hash the file, then send metadata to tracker.
        // User types: upload_file <group_id> <file_path>
        } else if (command == "upload_file") {
            std::string group_id, file_path;
            if (!(iss >> group_id >> file_path)) {
                std::cout << "[ERROR] Usage: upload_file <group_id> <file_path>"
                          << std::endl;
                std::cout << "> " << std::flush;
                continue;
            }

            // Hash the file locally — may take a moment for large files
            FileMetadata meta;
            if (!compute_file_metadata(file_path, meta)) {
                std::cout << "> " << std::flush;
                continue;
            }

            // Build full tracker command with all metadata
            // Format: upload_file <group_id> <file_name> <file_size>
            //         <file_hash> <piece_count>
            //         <piece_hash_0> ... <piece_hash_n>
            //         <my_ip> <my_port>
            std::string tracker_cmd = "upload_file "
                + group_id + " "
                + meta.file_name + " "
                + std::to_string(meta.file_size) + " "
                + meta.file_hash + " "
                + std::to_string(meta.piece_count);

            for (const auto& ph : meta.piece_hashes) {
                tracker_cmd += " " + ph;
            }

            // 127.0.0.1 for local testing
            // On a real network this would be our actual IP
            tracker_cmd += " 127.0.0.1 " + std::to_string(my_port);

            if (!send_to_tracker(tracker_fd, tracker_cmd)) {
                std::cerr << "[ERROR] Lost connection to tracker" << std::endl;
                break;
            }

            std::string response = recv_from_tracker(tracker_fd);
            std::cout << response << std::endl;

            // If tracker accepted it, register locally as a seeder
            // so other clients can download from us immediately
            if (response.rfind("[SUCCESS]", 0) == 0) {
                register_seeding_file(meta.file_name, file_path);
            }

            std::cout << "> " << std::flush;
            continue;

        // ── download_file ─────────────────────────────────────
        // Ask tracker for file metadata + seeder list,
        // then kick off a background parallel download.
        // User types: download_file <group_id> <file_name> <dest_path>
        } else if (command == "download_file") {
            std::string group_id, file_name, dest_path;
            if (!(iss >> group_id >> file_name >> dest_path)) {
                std::cout << "[ERROR] Usage: download_file <group_id> "
                             "<file_name> <dest_path>" << std::endl;
                std::cout << "> " << std::flush;
                continue;
            }

            // Ask tracker: "give me seeder list for this file"
            std::string tracker_cmd = "download_file "
                                    + group_id + " " + file_name;
            if (!send_to_tracker(tracker_fd, tracker_cmd)) {
                std::cerr << "[ERROR] Lost connection to tracker" << std::endl;
                break;
            }

            // First line is either [SUCCESS] download_info or [ERROR] ...
            std::string first = recv_from_tracker(tracker_fd);
            if (first.rfind("[ERROR]", 0) == 0) {
                std::cout << first << std::endl;
                std::cout << "> " << std::flush;
                continue;
            }

            // Read the rest of the multi-line metadata response
            std::string meta = recv_multiline(tracker_fd);

            // Start parallel download in background thread
            // Command loop stays responsive while download runs
            start_download(meta, dest_path);
            std::cout << "[INFO] Download started in background. "
                         "Use show_downloads to check progress."
                      << std::endl;
            std::cout << "> " << std::flush;
            continue;

        // ── show_downloads ────────────────────────────────────
        // Prints status of all ongoing and completed downloads.
        // Format from PDF: [C] [group_id] filename for completed
        } else if (command == "show_downloads") {
            show_downloads();
            std::cout << "> " << std::flush;
            continue;

        // ── stop_share ────────────────────────────────────────
        // Tells tracker to remove us as a seeder for a file.
        // User types: stop_share <group_id> <file_name>
        } else if (command == "stop_share") {
            std::string group_id, file_name;
            if (!(iss >> group_id >> file_name)) {
                std::cout << "[ERROR] Usage: stop_share <group_id> <file_name>"
                          << std::endl;
                std::cout << "> " << std::flush;
                continue;
            }

            // Tell tracker our IP:port so it knows which seeder to remove
            std::string tracker_cmd = "stop_share "
                                    + group_id + " "
                                    + file_name + " 127.0.0.1 "
                                    + std::to_string(my_port);

            if (!send_to_tracker(tracker_fd, tracker_cmd)) {
                std::cerr << "[ERROR] Lost connection to tracker" << std::endl;
                break;
            }

            std::string response = recv_from_tracker(tracker_fd);
            std::cout << response << std::endl;
            std::cout << "> " << std::flush;
            continue;

        // ── list_groups / list_files / list_requests ──────────
        // Multi-line responses — read until [END] sentinel
        } else if (command == "list_groups"   ||
                   command == "list_files"    ||
                   command == "list_requests") {

            if (!send_to_tracker(tracker_fd, line)) {
                std::cerr << "[ERROR] Lost connection to tracker" << std::endl;
                break;
            }

            // First line: [SUCCESS] ... or [ERROR] ...
            std::string first = recv_from_tracker(tracker_fd);
            if (first.rfind("[ERROR]", 0) == 0) {
                std::cout << first << std::endl;
            } else {
                // Multi-line — read until [END]
                std::string rest = recv_multiline(tracker_fd);
                std::cout << first << std::endl << rest << std::endl;
            }

            std::cout << "> " << std::flush;
            continue;

        // ── all other commands ────────────────────────────────
        // create_user, login, logout, create_group,
        // join_group, leave_group, accept_request
        // These all get a single-line response from tracker.
        } else {
            if (!send_to_tracker(tracker_fd, line)) {
                std::cerr << "[ERROR] Lost connection to tracker" << std::endl;
                break;
            }

            std::string response = recv_from_tracker(tracker_fd);
            if (response.empty()) {
                std::cerr << "[ERROR] Tracker closed connection" << std::endl;
                break;
            }

            std::cout << response << std::endl;
            std::cout << "> " << std::flush;
        }
    }
}

// ── main ──────────────────────────────────────────────────────
int main(int argc, char* argv[]) {

    // Expected: ./client <IP:PORT> <tracker_info_file> <my_port>
    if (argc != 4) {
        print_usage(argv[0]);
        return 1;
    }

    // Parse tracker IP:PORT from argv[1]
    std::string tracker_ip;
    int tracker_port;
    if (!parse_tracker_arg(argv[1], tracker_ip, tracker_port)) {
        print_usage(argv[0]);
        return 1;
    }

    // Parse our own listen port from argv[3]
    int my_port = std::atoi(argv[3]);
    if (my_port < 1024 || my_port > 65535) {
        std::cerr << "[ERROR] my_port must be between 1024 and 65535"
                  << std::endl;
        return 1;
    }

    std::string tracker_info_file = argv[2];
    std::cout << "[INFO] Tracker info file : " << tracker_info_file << std::endl;
    std::cout << "[INFO] My listen port    : " << my_port << std::endl;

    // Connect to tracker
    int tracker_fd = connect_to_tracker(tracker_ip, tracker_port);
    if (tracker_fd < 0) return 1;

    // Start peer server in background BEFORE command loop
    // This means other clients can download from us immediately
    // after we upload a file — no delay.
    if (!start_peer_server(my_port)) {
        std::cerr << "[ERROR] Failed to start peer server on port "
                  << my_port << std::endl;
        close(tracker_fd);
        return 1;
    }

    // Enter the interactive command loop
    command_loop(tracker_fd, my_port);

    close(tracker_fd);
    std::cout << "[INFO] Client exited." << std::endl;
    return 0;
}