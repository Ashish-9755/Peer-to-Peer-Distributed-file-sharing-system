#include "globals.h"

std::unordered_map<std::string, User>        g_users;
std::unordered_map<std::string, Group>       g_groups;
std::unordered_map<int,std::string> g_sessions;
std::unordered_map<std::string, FileMap>     g_files;   // NEW

std::mutex g_users_mutex;
std::mutex g_groups_mutex;
std::mutex g_sessions_mutex;
std::mutex g_files_mutex;   // NEW