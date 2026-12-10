#ifndef TRACKER_CONNECTION_H
#define TRACKER_CONNECTION_H

#include <string>

// Connects to the tracker at ip:port.
// Returns socket fd on success, -1 on failure.
int connect_to_tracker(const std::string& ip, int port);

// Send one command line to the tracker.
// Automatically appends '\n' — tracker's read_line() needs it.
// Returns true on success, false if send failed.
bool send_to_tracker(int tracker_fd, const std::string& message);

// Read one response line from the tracker.
// Blocks until '\n' is received.
// Returns empty string if connection closed.
std::string recv_from_tracker(int tracker_fd);

// Read a multi-line response until "[END]" is received.
// Used for list_groups, list_files, download_file responses.
// Returns the full response as one string.
std::string recv_multiline(int tracker_fd);

#endif
