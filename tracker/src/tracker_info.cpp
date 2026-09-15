#include "tracker_info.h"

#include <iostream>
#include <fstream>    // std::ifstream — for reading files
#include <sstream>    // std::istringstream — for parsing a line word by word

// --- Why std::ifstream instead of fopen()? ---
// Both work fine. ifstream is C++ style (cleaner for string handling),
// fopen is C style. The assignment bans "filesystem libraries" which refers
// to std::filesystem (C++17's path/directory library) — NOT basic file I/O.
// Reading a config file with ifstream is completely standard and allowed.

bool parse_tracker_info(const std::string& filename, std::vector<TrackerInfo>& infos) {
    // Open the file for reading.
    // ifstream's constructor takes the filename and tries to open it.
    std::ifstream file(filename);

    // If the file couldn't be opened (doesn't exist, no permission, etc.),
    // the stream evaluates to false.
    if (!file.is_open()) {
        std::cerr << "[ERROR] Cannot open tracker info file: " << filename << std::endl;
        return false;
    }

    std::string line;
    int line_number = 0;

    // std::getline reads one line at a time from the file into 'line'.
    // The while loop continues until the file runs out of lines.
    while (std::getline(file, line)) {
        line_number++;

        // Skip empty lines (e.g. trailing newline at end of file)
        if (line.empty()) continue;

        // istringstream lets us treat a string like a stream,
        // so we can use >> to extract words from it one by one —
        // just like reading from std::cin but from a string.
        std::istringstream iss(line);

        TrackerInfo info;

        // Extract: tracker_id (int), ip (string), port (int)
        // The >> operator skips whitespace between tokens automatically.
        // If extraction fails (wrong format), the stream goes into a fail state
        // and evaluates to false.
        if (!(iss >> info.tracker_id >> info.ip >> info.port)) {
            std::cerr << "[ERROR] Bad format at line " << line_number
                      << " in " << filename << std::endl;
            std::cerr << "  Expected: <tracker_id> <ip> <port>" << std::endl;
            std::cerr << "  Got:      " << line << std::endl;
            return false;
        }

        // Basic range check — tracker IDs must be 0 or 1 (exactly 2 trackers)
        if (info.tracker_id < 0 || info.tracker_id > 1) {
            std::cerr << "[ERROR] tracker_id must be 0 or 1, got: "
                      << info.tracker_id << std::endl;
            return false;
        }

        // Port numbers are 16-bit unsigned — valid range 1–65535.
        // Ports 0–1023 are "well-known" (reserved for system services),
        // so we warn if someone accidentally uses one.
        if (info.port < 1024 || info.port > 65535) {
            std::cerr << "[ERROR] Port must be between 1024 and 65535, got: "
                      << info.port << std::endl;
            return false;
        }

        infos.push_back(info);
    }

    // The file should have exactly 2 entries (one per tracker)
    if (infos.size() != 2) {
        std::cerr << "[ERROR] tracker_info.txt must have exactly 2 entries, found: "
                  << infos.size() << std::endl;
        return false;
    }

    return true; // all good
}

void print_usage(const char* program_name) {
    std::cerr << "Usage: " << program_name << " <tracker_info_file> <tracker_no>" << std::endl;
    std::cerr << "  tracker_info_file : path to the tracker config file" << std::endl;
    std::cerr << "  tracker_no        : which tracker this is (0 or 1)" << std::endl;
    std::cerr << "Example: ./tracker tracker_info.txt 0" << std::endl;
}