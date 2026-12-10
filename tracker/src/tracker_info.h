#ifndef TRACKER_INFO_H  
#define TRACKER_INFO_H  

#include <string>
#include <vector>


struct TrackerInfo {
    int tracker_id;
    std::string ip;
    int port;
};

bool parse_tracker_info(const std::string& filename, std::vector<TrackerInfo>& infos);

void print_usage(const char* program_name);

#endif 