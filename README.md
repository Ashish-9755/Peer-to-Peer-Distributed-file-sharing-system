# AOS Assignment 3 — Peer-to-Peer Distributed File Sharing System
**Roll Number:** 2026201040  
**Course:** Advanced Operating Systems, Monsoon 2026  
**Institute:** IIIT Hyderabad  

---

## Compilation

### Tracker
```bash
cd tracker
make
```

### Client
```bash
cd client
make
```

### Clean build artifacts
```bash
cd tracker && make clean
cd client && make clean
```

---

## Running the System

### Step 1: Start both trackers (in separate terminals)
```bash
cd tracker
./tracker ../tracker_info.txt 0   # Tracker 0 on 127.0.0.1:9001
./tracker ../tracker_info.txt 1   # Tracker 1 on 127.0.0.1:9002
```

### Step 2: Start clients (in separate terminals)
```bash
cd client
./client 127.0.0.1:9001 ../tracker_info.txt 8001  # Client 1
./client 127.0.0.1:9002 ../tracker_info.txt 8002  # Client 2
./client 127.0.0.1:9001 ../tracker_info.txt 8003  # Client 3
```

### tracker_info.txt format
```bash
0 127.0.0.1 9001
1 127.0.0.1 9002
Each line: `<tracker_id> <ip> <port>`
```
---

## Supported Commands

### User Management
```bash
create_user <user_id> <password> # Register new user
login <user_id> <password> # Login to session
logout # End session
```

### Group Management
```bash
create_group <group_id> # Create group (you become owner)
join_group <group_id> # Send join request
leave_group <group_id> # Leave a group
list_groups # List all groups
list_requests <group_id> # List pending requests (owner only)
accept_request <group_id> <user_id> # Accept join request (owner only)
```

### File Operations
```bash
upload_file <group_id> <file_path> # Share a file with group
list_files <group_id> # List files in group
download_file <group_id> <file_name> <dest> # Download file from group
show_downloads # Show download progress
stop_share <group_id> <file_name> # Stop sharing a file
quit # Exit client
```

---

## Architecture Overview

┌─────────────┐ TCP ┌─────────────┐
│ Tracker 0 │◄────────────►│ Tracker 1 │
│ port 9001 │ sync proto │ port 9002 │
└──────┬──────┘ └──────┬──────┘
│ TCP │ TCP
│ │
┌──────┴──────┐ ┌──────┴──────┐
│ Client A │◄────────────►│ Client B │
│ port 8001 │ P2P pieces │ port 8002 │
└────-────────┘ └─────────────┘


### Key components:

**Tracker side:**
- `server_socket` — TCP listen/accept
- `client_handler` — one thread per connected client
- `auth` — user registration and login
- `group_manager` — group CRUD and membership
- `file_manager` — file metadata storage and seeder registry
- `sync` — tracker-to-tracker state synchronization

**Client side:**
- `tracker_connection` — TCP connection to tracker
- `file_ops` — reads files, computes SHA1 hashes per 512KB piece
- `peer_server` — listens for incoming piece requests from other clients
- `peer_client` — connects to seeders to download individual pieces
- `download_manager` — orchestrates parallel multi-peer downloads

---

## Key Algorithms

### SHA1 Hashing (RFC 3174)
Implemented from scratch without external libraries.
- Each file is split into 512KB pieces
- SHA1 computed for each piece individually
- SHA1 computed for entire file
- All hashes sent to tracker during upload
- Each downloaded piece verified against expected hash
- Corrupted pieces discarded and re-requested from different seeder

### Piece Selection Strategy
Round-robin across available seeders:
- Piece 0 → Seeder 0, Piece 1 → Seeder 1, etc.
- Spreads load evenly across all seeders
- If a seeder fails for a piece, tries next seeder in list
- All pieces downloaded in parallel (one thread per piece)

### Tracker Synchronization (Push Model)
- Every write operation (create_user, create_group, upload_file, accept_request)
  is immediately pushed to the peer tracker via a persistent TCP connection
- On reconnect after downtime: full state dump sent to peer
- Sync connections identified by "TRACKER_SYNC <id>" as first message
- Sessions (login state) are NOT synced — local to each tracker
- System remains functional with only one tracker online

### Threading Model
- Tracker: one pthread per connected client, detached
- Client peer server: one pthread per incoming piece request, detached  
- Client download: one pthread per piece download, joined after all complete
- All shared data protected by std::mutex with std::lock_guard (RAII)

---

## Network Protocol Design

### Client ↔ Tracker Protocol
Text-based, newline-delimited:
Request: COMMAND arg1 arg2 ...\n
Response: [SUCCESS] message\n
[ERROR] message\n
Request: COMMAND arg1 arg2 ...\n
Response: [SUCCESS] message\n
[ERROR] message\n

Multi-line responses (list_groups, list_files, download_file) terminated by `[END]\n`

### Client ↔ Client (Peer) Protocol
Binary-aware, for piece transfers:
Request: GET_PIECE <file_name> <piece_index>\n
Response: PIECE_SIZE <n>\n
<n raw bytes of piece data>
Error: ERROR <message>\n


### Tracker ↔ Tracker Sync Protocol
Push-based, newline-delimited:
TRACKER_SYNC <id> # Handshake: identifies sync connection
SYNC_USER <uid> <pwd> # New user created
SYNC_GROUP <gid> <owner> # New group created
SYNC_MEMBER <gid> <uid> # User accepted into group
SYNC_JOIN_REQUEST <gid> <uid> # User requested to join
SYNC_FILE <gid> <name> <size> <hash> <n> <hashes...> <ip> <port>
SYNC_FULL_STATE_START # Begin full state dump
SYNC_FULL_STATE_END # End full state dump


---

## Data Structures

| Structure | Location | Purpose |
|-----------|----------|---------|
| `unordered_map<string, User>` | globals.cpp | User registry |
| `unordered_map<string, Group>` | globals.cpp | Group registry |
| `unordered_map<int, string>` | globals.cpp | Active sessions (fd→user) |
| `unordered_map<string, FileMap>` | globals.cpp | File metadata per group |
| `unordered_map<string, string>` | peer_server.cpp | Files being seeded locally |
| `vector<DownloadRecord*>` | download_manager.cpp | Download progress tracking |

Each shared structure protected by a dedicated `std::mutex`.

---

## Assumptions

1. Clients run on the same machine for local testing (IP hardcoded to 127.0.0.1)
2. Exactly 2 trackers always specified in tracker_info.txt
3. File names within a group must be unique
4. Tracker state is in-memory only — not persisted across restarts
5. Owner cannot leave their own group
6. Login sessions are not synced between trackers (re-login required if switching trackers)
7. Piece size is exactly 512KB (524288 bytes); last piece may be smaller

---

## Implemented Features

- [x] User registration and authentication
- [x] Group creation, join requests, membership management
- [x] File upload (metadata + hash registration with tracker)
- [x] File download (multi-peer, parallel piece download)
- [x] SHA1 integrity verification at piece and file level
- [x] Concurrent downloads (multiple files simultaneously)
- [x] Peer server (seeding pieces to other clients)
- [x] show_downloads with completion status
- [x] stop_share
- [x] Dual tracker with push-based synchronization
- [x] Automatic full state sync on tracker reconnect
- [x] Thread-safe shared data structures

## Known Limitations

- Client IP is hardcoded to 127.0.0.1 (loopback) — for multi-machine deployment, pass IP as argument
- No persistence — tracker state lost on restart
- No encryption of passwords or data in transit

---

## Testing

### Basic single-tracker test
```bash
# Terminal 1
./tracker ../tracker_info.txt 0

# Terminal 2
./client 127.0.0.1:9001 ../tracker_info.txt 8001
> create_user alice pass123
> login alice pass123
> create_group grp1
> upload_file grp1 /path/to/file.txt

# Terminal 3
./client 127.0.0.1:9001 ../tracker_info.txt 8002
> create_user bob pass456
> login bob pass456
> join_group grp1

# Back in Terminal 2
> accept_request grp1 bob

# Back in Terminal 3
> download_file grp1 file.txt /tmp/file_downloaded.txt
> show_downloads
```

### Verify file integrity
```bash
sha1sum /path/to/file.txt /tmp/file_downloaded.txt
# Both hashes must match
```

### Tracker sync test
```bash
# Start both trackers
./tracker ../tracker_info.txt 0
./tracker ../tracker_info.txt 1

# Create user via tracker 0
./client 127.0.0.1:9001 ../tracker_info.txt 8001
> create_user alice pass123

# Login via tracker 1 — should work (sync successful)
./client 127.0.0.1:9002 ../tracker_info.txt 8002
> login alice pass123
```

---

## File Structure
2026201040_A3/
├── README.md
├── tracker_info.txt
├── tracker/
│ ├── Makefile
│ └── src/
│ ├── main.cpp
│ ├── server_socket.h / .cpp
│ ├── tracker_info.h / .cpp
│ ├── client_handler.h / .cpp
│ ├── globals.h / .cpp
│ ├── auth.h / .cpp
│ ├── group_manager.h / .cpp
│ ├── file_manager.h / .cpp
│ └── sync.h / .cpp
└── client/
├── Makefile
└── src/
├── main.cpp
├── tracker_connection.h / .cpp
├── file_ops.h / .cpp
├── sha1.h / .cpp
├── peer_server.h / .cpp
├── peer_client.h / .cpp
└── download_manager.h / .cpp
