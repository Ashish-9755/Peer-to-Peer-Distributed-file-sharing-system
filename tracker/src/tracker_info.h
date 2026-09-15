#ifndef TRACKER_INFO_H   // "include guard" — prevents this header from being
#define TRACKER_INFO_H   // included twice in the same compilation unit

#include <string>
#include <vector>

// Holds the parsed information for ONE tracker instance.
// e.g. for the line "0 127.0.0.1 9001" in tracker_info.txt:
//   tracker_id = 0, ip = "127.0.0.1", port = 9001
struct TrackerInfo {
    int tracker_id;
    std::string ip;
    int port;
};

// Reads tracker_info.txt and fills a vector of TrackerInfo structs.
// Returns true on success, false on any error (file not found, bad format, etc.)
// 'infos' is passed by reference — the function fills it directly.
bool parse_tracker_info(const std::string& filename, std::vector<TrackerInfo>& infos);

// Prints usage instructions when the user runs the tracker incorrectly.
void print_usage(const char* program_name);

#endif // TRACKER_INFO_H