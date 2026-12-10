#ifndef PEER_SERVER_H
#define PEER_SERVER_H

#include <string>

// Starts the peer server in a background thread.
// This server listens on my_port for incoming piece requests
// from other clients who want to download files from us.
// Returns true if server started successfully.
bool start_peer_server(int my_port);

void register_seeding_file(const std::string& file_name,const std::string& file_path);

#endif