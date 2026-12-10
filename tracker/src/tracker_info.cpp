#include "tracker_info.h"

#include <iostream>
#include <fstream>    
#include <sstream>   

bool parse_tracker_info(const std::string& filename, std::vector<TrackerInfo>& infos) {

    std::ifstream file(filename);

    if (!file.is_open()) {
        std::cerr << "[ERROR] Cannot open tracker info file: " << filename << std::endl;
        return false;
    }

    std::string line;
    int line_number = 0;

    while (std::getline(file, line)) {
        line_number++;
        if (line.empty()) continue;


        std::istringstream iss(line);

        TrackerInfo info;

        if (!(iss >> info.tracker_id >> info.ip >> info.port)) {
            std::cerr << "[ERROR] Bad format at line " << line_number
                      << " in " << filename << std::endl;
            std::cerr << "  Expected: <tracker_id> <ip> <port>" << std::endl;
            std::cerr << "  Got:      " << line << std::endl;
            return false;
        }

        if (info.tracker_id < 0 || info.tracker_id > 1) {
            std::cerr << "[ERROR] tracker_id must be 0 or 1, got: "
                      << info.tracker_id << std::endl;
            return false;
        }

        if (info.port < 1024 || info.port > 65535) {
            std::cerr << "[ERROR] Port must be between 1024 and 65535, got: "
                      << info.port << std::endl;
            return false;
        }

        infos.push_back(info);
    }

    if (infos.size() != 2) {
        std::cerr << "[ERROR] tracker_info.txt must have exactly 2 entries, found: "
                  << infos.size() << std::endl;
        return false;
    }

    return true; 
}

void print_usage(const char* program_name) {
    std::cerr << "Usage: " << program_name << " <tracker_info_file> <tracker_no>" << std::endl;
    std::cerr << "  tracker_info_file : path to the tracker config file" << std::endl;
    std::cerr << "  tracker_no        : which tracker this is (0 or 1)" << std::endl;
    std::cerr << "Example: ./tracker tracker_info.txt 0" << std::endl;
}