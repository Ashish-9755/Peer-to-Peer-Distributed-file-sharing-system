#ifndef AUTH_H
#define AUTH_H

#include <string>



void handle_create_user(int client_fd, const std::string& user_id,
                        const std::string& password);

void handle_login(int client_fd, const std::string& user_id,
                  const std::string& password);

void handle_logout(int client_fd);

#endif