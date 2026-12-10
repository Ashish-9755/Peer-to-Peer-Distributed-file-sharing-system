#ifndef FILE_MANAGER_H
#define FILE_MANAGER_H

#include <string>
#include <vector>

void handle_upload_file(int client_fd,
                        const std::string& group_id,
                        const std::string& file_name,
                        long long file_size,
                        const std::string& file_hash,
                        const std::vector<std::string>& piece_hashes,
                        const std::string& seeder_ip,
                        int seeder_port);

void handle_list_files(int client_fd, const std::string& group_id);

// Returns seeder list + file metadata so client can start downloading
void handle_download_file(int client_fd,
                          const std::string& group_id,
                          const std::string& file_name);

// Removes this client as a seeder for a file
void handle_stop_share(int client_fd,
                       const std::string& group_id,
                       const std::string& file_name,
                       const std::string& seeder_ip,
                       int seeder_port);

#endif