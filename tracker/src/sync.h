#ifndef SYNC_H
#define SYNC_H

#include <string>
#include "tracker_info.h"

// Called once at startup.
// Starts a background thread that:
//   1. Connects to the other tracker
//   2. Listens for incoming sync messages from it
//   3. Reconnects automatically if the other tracker goes down
void start_sync(int my_tracker_no,
                const std::vector<TrackerInfo>& all_trackers);

// Called after every write operation (create_user, create_group etc.)
// Sends a sync message to the other tracker.
// If the other tracker is offline, the message is dropped —
// the other tracker will do a full state pull when it comes back online.
void sync_to_peer(const std::string& message);

// Called when a tracker comes back online.
// Sends our full current state to the peer so it catches up.
void send_full_state_to_peer();


void apply_sync_from_peer(const std::string& message);
#endif