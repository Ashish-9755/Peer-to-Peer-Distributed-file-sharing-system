#ifndef GLOBALS_H
#define GLOBALS_H

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <mutex>

// --- Existing structs ---
struct User {
    std::string user_id;
    std::string password;
};

struct Group {
    std::string group_id;
    std::string owner_id;
    std::unordered_set<std::string> members;
    std::unordered_set<std::string> pending_requests;
};

// --- NEW: stores metadata about one shared file ---
struct PeerInfo {
    std::string ip;    // client's IP that has this file
    int port;          // client's listening port for P2P transfers
};

struct FileInfo {
    std::string file_name;
    long long   file_size;          // in bytes
    std::string file_hash;          // SHA1 of entire file
    std::vector<std::string> piece_hashes;  // SHA1 of each 512KB piece
    std::vector<PeerInfo>    seeders;       // clients that have this file
};

// Key: group_id -> (file_name -> FileInfo)
// A file is identified by group + name combination
using FileMap = std::unordered_map<std::string, FileInfo>;

// --- Global shared state ---
extern std::unordered_map<std::string, User>     g_users;
extern std::unordered_map<std::string, Group>    g_groups;
extern std::unordered_map<int,         std::string> g_sessions;
extern std::unordered_map<std::string, FileMap>  g_files;  // NEW

extern std::mutex g_users_mutex;
extern std::mutex g_groups_mutex;
extern std::mutex g_sessions_mutex;
extern std::mutex g_files_mutex;   // NEW

#endif