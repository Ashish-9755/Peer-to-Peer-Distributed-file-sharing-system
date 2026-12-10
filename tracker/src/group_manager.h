#ifndef GROUP_MANAGER_H
#define GROUP_MANAGER_H

#include <string>

void handle_create_group(int client_fd, const std::string& group_id);
void handle_join_group(int client_fd, const std::string& group_id);
void handle_leave_group(int client_fd, const std::string& group_id);
void handle_list_groups(int client_fd);
void handle_list_requests(int client_fd, const std::string& group_id);
void handle_accept_request(int client_fd, const std::string& group_id,
                           const std::string& requester_id);

#endif