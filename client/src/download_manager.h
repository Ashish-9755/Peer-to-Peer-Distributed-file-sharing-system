#ifndef DOWNLOAD_MANAGER_H
#define DOWNLOAD_MANAGER_H

#include <string>
#include <vector>

struct SeederInfo {
    std::string ip;
    int port;
};

// Starts a download in a background thread.
// Parses the tracker's download_file response,
// fetches pieces from seeders in parallel,
// writes assembled file to dest_path.
void start_download(const std::string& tracker_response,
                    const std::string& dest_path);

// Prints status of all ongoing/completed downloads
void show_downloads();

#endif