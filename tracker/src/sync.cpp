#include "sync.h"
#include "globals.h"
#include "tracker_info.h"

#include <iostream>
#include <string>
#include <sstream>
#include <cstring>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

// ── Peer tracker connection state ─────────────────────────────
// We keep one persistent connection to the other tracker.
// If it drops, the reconnect thread re-establishes it.
static int        g_peer_fd   = -1;   // socket to other tracker, -1 if offline
static std::mutex g_peer_mutex;       // protects g_peer_fd

// Info about the OTHER tracker (not us)
static TrackerInfo g_peer_info;
static int         g_my_no;

static void apply_sync_message(const std::string& msg);

// ── Helper: send one line to peer tracker ─────────────────────
static bool send_line(int fd, const std::string& msg) {
    std::string line = msg + "\n";
    size_t sent = 0;
    while (sent < line.size()) {
        ssize_t n = send(fd, line.c_str() + sent,
                         line.size() - sent, 0);
        if (n <= 0) return false;
        sent += n;
    }
    return true;
}

// ── Helper: read one line from peer tracker ───────────────────
static std::string read_line(int fd) {
    std::string line;
    char ch;
    while (true) {
        ssize_t n = recv(fd, &ch, 1, 0);
        if (n <= 0) return "";
        if (ch == '\n') break;
        if (ch == '\r') continue;
        line += ch;
    }
    return line;
}

void apply_sync_from_peer(const std::string& message) {
    apply_sync_message(message);
}
// ── Apply an incoming sync message to our local state ─────────
// This is called when we RECEIVE a sync message from the other tracker.
// It's essentially replaying the same write the other tracker did.
static void apply_sync_message(const std::string& msg) {
    std::istringstream iss(msg);
    std::string op;
    iss >> op;

    if (op == "SYNC_USER") {
        // SYNC_USER <user_id> <password>
        std::string uid, pwd;
        if (!(iss >> uid >> pwd)) return;

        std::lock_guard<std::mutex> lock(g_users_mutex);
        if (g_users.count(uid) == 0) {
            User u;
            u.user_id  = uid;
            u.password = pwd;
            g_users[uid] = u;
            std::cout << "[SYNC] Applied: new user " << uid << std::endl;
        }

    } else if (op == "SYNC_GROUP") {
        // SYNC_GROUP <group_id> <owner_id>
        std::string gid, owner;
        if (!(iss >> gid >> owner)) return;

        std::lock_guard<std::mutex> lock(g_groups_mutex);
        if (g_groups.count(gid) == 0) {
            Group g;
            g.group_id = gid;
            g.owner_id = owner;
            g.members.insert(owner);
            g_groups[gid] = g;
            std::cout << "[SYNC] Applied: new group " << gid << std::endl;
        }

    } else if (op == "SYNC_MEMBER") {
        // SYNC_MEMBER <group_id> <user_id>
        std::string gid, uid;
        if (!(iss >> gid >> uid)) return;

        std::lock_guard<std::mutex> lock(g_groups_mutex);
        if (g_groups.count(gid) > 0) {
            g_groups[gid].members.insert(uid);
            g_groups[gid].pending_requests.erase(uid);
            std::cout << "[SYNC] Applied: " << uid
                      << " joined " << gid << std::endl;
        }

    } else if (op == "SYNC_JOIN_REQUEST") {
        // SYNC_JOIN_REQUEST <group_id> <user_id>
        std::string gid, uid;
        if (!(iss >> gid >> uid)) return;

        std::lock_guard<std::mutex> lock(g_groups_mutex);
        if (g_groups.count(gid) > 0) {
            g_groups[gid].pending_requests.insert(uid);
            std::cout << "[SYNC] Applied: join request "
                      << uid << " -> " << gid << std::endl;
        }

    } else if (op == "SYNC_FILE") {
        // SYNC_FILE <group_id> <file_name> <file_size> <file_hash>
        //           <piece_count> <piece_hash_0> ... <seeder_ip> <seeder_port>
        std::string gid, fname, fhash, sip;
        long long fsize;
        int piece_count, sport;

        if (!(iss >> gid >> fname >> fsize >> fhash >> piece_count))
            return;

        std::vector<std::string> piece_hashes;
        for (int i = 0; i < piece_count; i++) {
            std::string ph;
            if (!(iss >> ph)) return;
            piece_hashes.push_back(ph);
        }

        if (!(iss >> sip >> sport)) return;

        std::lock_guard<std::mutex> lock(g_files_mutex);
        FileInfo& fi = g_files[gid][fname];
        if (fi.file_name.empty()) {
            fi.file_name    = fname;
            fi.file_size    = fsize;
            fi.file_hash    = fhash;
            fi.piece_hashes = piece_hashes;
        }
        // Add seeder if not already there
        bool found = false;
        for (const auto& s : fi.seeders)
            if (s.ip == sip && s.port == sport) { found = true; break; }
        if (!found) {
            PeerInfo pi; pi.ip = sip; pi.port = sport;
            fi.seeders.push_back(pi);
        }
        std::cout << "[SYNC] Applied: file " << fname
                  << " in group " << gid << std::endl;

    } else if (op == "SYNC_FULL_STATE_START") {
        // The other tracker is sending us its full state.
        // We just keep applying the individual SYNC_ messages that follow.
        std::cout << "[SYNC] Receiving full state from peer..." << std::endl;

    } else if (op == "SYNC_FULL_STATE_END") {
        std::cout << "[SYNC] Full state sync complete." << std::endl;

    } else {
        std::cout << "[SYNC] Unknown sync op: " << op << std::endl;
    }
}

// ── Thread: receive sync messages from peer tracker ───────────
// Runs continuously, reading sync lines from the peer.
// If connection drops, tries to reconnect every 5 seconds.
struct SyncArgs {
    TrackerInfo peer;
};

static void* sync_receiver_thread(void* arg) {
    (void)arg;

    while (true) {
        // Try to connect to peer tracker
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) { sleep(5); continue; }

        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(g_peer_info.port);
        inet_pton(AF_INET, g_peer_info.ip.c_str(), &addr.sin_addr);

        if (connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
            // Peer tracker is offline — wait and retry
            close(fd);
            sleep(5);
            continue;
        }

        std::cout << "[SYNC] Connected to peer tracker "
                  << g_peer_info.ip << ":" << g_peer_info.port << std::endl;

        // Identify ourselves as a tracker sync connection
        // (not a client connection)
        send_line(fd, "TRACKER_SYNC " + std::to_string(g_my_no));

        // Store the fd so sync_to_peer() can use it
        {
            std::lock_guard<std::mutex> lock(g_peer_mutex);
            g_peer_fd = fd;
        }

        // Send our full state to the peer so it catches up
        // (in case it was offline and missed some updates)
        send_full_state_to_peer();

        // Now just listen for incoming sync messages from the peer
        while (true) {
            std::string line = read_line(fd);
            if (line.empty()) {
                std::cout << "[SYNC] Peer tracker disconnected" << std::endl;
                break;
            }
            apply_sync_message(line);
        }

        // Connection lost — clean up and retry
        {
            std::lock_guard<std::mutex> lock(g_peer_mutex);
            g_peer_fd = -1;
        }
        close(fd);
        std::cout << "[SYNC] Will retry peer connection in 5s..." << std::endl;
        sleep(5);
    }

    return nullptr;
}

// ── Public API ────────────────────────────────────────────────

void start_sync(int my_tracker_no,
                const std::vector<TrackerInfo>& all_trackers) {
    g_my_no = my_tracker_no;

    // Find the OTHER tracker's info
    for (const auto& t : all_trackers) {
        if (t.tracker_id != my_tracker_no) {
            g_peer_info = t;
            break;
        }
    }

    std::cout << "[SYNC] Will sync with tracker "
              << g_peer_info.tracker_id
              << " at " << g_peer_info.ip
              << ":" << g_peer_info.port << std::endl;

    // Start background thread that maintains sync connection
    pthread_t t;
    pthread_create(&t, nullptr, sync_receiver_thread, nullptr);
    pthread_detach(t);
}

void sync_to_peer(const std::string& message) {
    std::lock_guard<std::mutex> lock(g_peer_mutex);
    if (g_peer_fd < 0) {
        // Other tracker is offline — drop the message.
        // It will get full state when it comes back online.
        return;
    }
    if (!send_line(g_peer_fd, message)) {
        std::cerr << "[SYNC] Failed to send to peer" << std::endl;
        close(g_peer_fd);
        g_peer_fd = -1;
    }
}

void send_full_state_to_peer() {
    // Lock all three data structures while we snapshot state
    // We lock in a fixed order (users -> groups -> files)
    // to prevent deadlock — ALWAYS lock in the same order everywhere.
    std::lock_guard<std::mutex> lu(g_users_mutex);
    std::lock_guard<std::mutex> lg(g_groups_mutex);
    std::lock_guard<std::mutex> lf(g_files_mutex);

    std::lock_guard<std::mutex> lp(g_peer_mutex);
    if (g_peer_fd < 0) return;

    send_line(g_peer_fd, "SYNC_FULL_STATE_START");

    // Send all users
    for (const auto& pair : g_users) {
        send_line(g_peer_fd,
            "SYNC_USER " + pair.second.user_id
            + " " + pair.second.password);
    }

    // Send all groups + their members
    for (const auto& pair : g_groups) {
        const Group& g = pair.second;
        send_line(g_peer_fd,
            "SYNC_GROUP " + g.group_id + " " + g.owner_id);
        for (const auto& m : g.members) {
            if (m != g.owner_id) {  // owner already added by SYNC_GROUP
                send_line(g_peer_fd,
                    "SYNC_MEMBER " + g.group_id + " " + m);
            }
        }
        for (const auto& r : g.pending_requests) {
            send_line(g_peer_fd,
                "SYNC_JOIN_REQUEST " + g.group_id + " " + r);
        }
    }

    // Send all files
    for (const auto& gp : g_files) {
        const std::string& gid = gp.first;
        for (const auto& fp : gp.second) {
            const FileInfo& fi = fp.second;
            for (const auto& s : fi.seeders) {
                std::string msg = "SYNC_FILE "
                    + gid + " "
                    + fi.file_name + " "
                    + std::to_string(fi.file_size) + " "
                    + fi.file_hash + " "
                    + std::to_string(fi.piece_hashes.size());
                for (const auto& ph : fi.piece_hashes)
                    msg += " " + ph;
                msg += " " + s.ip + " " + std::to_string(s.port);
                send_line(g_peer_fd, msg);
            }
        }
    }

    send_line(g_peer_fd, "SYNC_FULL_STATE_END");
    std::cout << "[SYNC] Full state sent to peer" << std::endl;
}