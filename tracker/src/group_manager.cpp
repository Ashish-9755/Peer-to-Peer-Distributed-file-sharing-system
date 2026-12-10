#include "group_manager.h"
#include "globals.h"

#include <iostream>
#include <string>
#include <mutex>
#include <sys/socket.h>


static void send_response(int client_fd, const std::string& msg) {
    std::string r = msg + "\n";
    send(client_fd, r.c_str(), r.size(), 0);
}


static std::string get_logged_in_user(int client_fd) {
    std::lock_guard<std::mutex> lock(g_sessions_mutex);
    if (g_sessions.count(client_fd) == 0) return "";
    return g_sessions[client_fd];
}

void handle_create_group(int client_fd, const std::string& group_id) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    if (group_id.empty()) {
        send_response(client_fd, "[ERROR] group_id cannot be empty");
        return;
    }

    std::lock_guard<std::mutex> lock(g_groups_mutex);

    if (g_groups.count(group_id) > 0) {
        send_response(client_fd, "[ERROR] Group already exists: " + group_id);
        return;
    }

    Group g;
    g.group_id  = group_id;
    g.owner_id  = user_id;
    g.members.insert(user_id);   
    g_groups[group_id] = g;

    std::cout << "[GROUP] Created: " << group_id
              << " by " << user_id << std::endl;
    send_response(client_fd, "[SUCCESS] Group created: " + group_id);
}


void handle_join_group(int client_fd, const std::string& group_id) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    std::lock_guard<std::mutex> lock(g_groups_mutex);

    if (g_groups.count(group_id) == 0) {
        send_response(client_fd, "[ERROR] Group not found: " + group_id);
        return;
    }

    Group& g = g_groups[group_id];  


    if (g.members.count(user_id) > 0) {
        send_response(client_fd, "[ERROR] Already a member of: " + group_id);
        return;
    }


    if (g.pending_requests.count(user_id) > 0) {
        send_response(client_fd, "[ERROR] Join request already pending for: "
                      + group_id);
        return;
    }

    g.pending_requests.insert(user_id);

    std::cout << "[GROUP] Join request: " << user_id
              << " -> " << group_id << std::endl;
    send_response(client_fd, "[SUCCESS] Join request sent for group: " + group_id);
}


void handle_leave_group(int client_fd, const std::string& group_id) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    std::lock_guard<std::mutex> lock(g_groups_mutex);

    if (g_groups.count(group_id) == 0) {
        send_response(client_fd, "[ERROR] Group not found: " + group_id);
        return;
    }

    Group& g = g_groups[group_id];


    if (g.owner_id == user_id) {
        send_response(client_fd,
            "[ERROR] Owner cannot leave the group. Delete it instead.");
        return;
    }

    if (g.members.count(user_id) == 0) {
        send_response(client_fd, "[ERROR] Not a member of: " + group_id);
        return;
    }

    g.members.erase(user_id);

    std::cout << "[GROUP] " << user_id << " left " << group_id << std::endl;
    send_response(client_fd, "[SUCCESS] Left group: " + group_id);
}


void handle_list_groups(int client_fd) {

    std::lock_guard<std::mutex> lock(g_groups_mutex);

    if (g_groups.empty()) {
        send_response(client_fd, "[SUCCESS] No groups available");
        return;
    }


    std::string response = "[SUCCESS] Groups:\n";
    for (const auto& pair : g_groups) {
        const Group& g = pair.second;
        response += "  " + g.group_id
                 + " | owner: " + g.owner_id
                 + " | members: " + std::to_string(g.members.size())
                 + "\n";
    }
    response += "[END]\n";  

    send(client_fd, response.c_str(), response.size(), 0);
}


void handle_list_requests(int client_fd, const std::string& group_id) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    std::lock_guard<std::mutex> lock(g_groups_mutex);

    if (g_groups.count(group_id) == 0) {
        send_response(client_fd, "[ERROR] Group not found: " + group_id);
        return;
    }

    Group& g = g_groups[group_id];


    if (g.owner_id != user_id) {
        send_response(client_fd,
            "[ERROR] Only the group owner can list requests");
        return;
    }

    if (g.pending_requests.empty()) {
        send_response(client_fd, "[SUCCESS] No pending requests for: " + group_id);
        return;
    }

    std::string response = "[SUCCESS] Pending requests for " + group_id + ":\n";
    for (const auto& req : g.pending_requests) {
        response += "  " + req + "\n";
    }
    response += "[END]\n";

    send(client_fd, response.c_str(), response.size(), 0);
}


void handle_accept_request(int client_fd, const std::string& group_id,
                           const std::string& requester_id) {

    std::string user_id = get_logged_in_user(client_fd);
    if (user_id.empty()) {
        send_response(client_fd, "[ERROR] Not logged in");
        return;
    }

    std::lock_guard<std::mutex> lock(g_groups_mutex);

    if (g_groups.count(group_id) == 0) {
        send_response(client_fd, "[ERROR] Group not found: " + group_id);
        return;
    }

    Group& g = g_groups[group_id];

    if (g.owner_id != user_id) {
        send_response(client_fd,
            "[ERROR] Only the group owner can accept requests");
        return;
    }

    if (g.pending_requests.count(requester_id) == 0) {
        send_response(client_fd,
            "[ERROR] No pending request from: " + requester_id);
        return;
    }


    g.pending_requests.erase(requester_id);
    g.members.insert(requester_id);

    std::cout << "[GROUP] " << requester_id
              << " accepted into " << group_id
              << " by " << user_id << std::endl;

    send_response(client_fd, "[SUCCESS] " + requester_id
                  + " is now a member of " + group_id);
}