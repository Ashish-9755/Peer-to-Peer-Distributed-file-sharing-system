#include <iostream>
#include <vector>
#include <cstdlib>    // std::atoi — converts a C-string like "0" to integer 0

#include "tracker_info.h"

int main(int argc, char* argv[]) {

    // --- Step 1: Validate argument count ---
    // argc includes the program name itself, so argc == 3 means:
    //   argv[0] = "./tracker"
    //   argv[1] = "tracker_info.txt"
    //   argv[2] = "0"
    if (argc != 3) {
        print_usage(argv[0]);
        return 1; // non-zero exit = error
    }

    // --- Step 2: Parse tracker_no from argv[2] ---
    // argv[2] is a raw C-string (char*). atoi converts it to int.
    // atoi("0") = 0, atoi("1") = 1, atoi("abc") = 0 (silent failure — we validate below)
    int tracker_no = std::atoi(argv[2]);

    if (tracker_no != 0 && tracker_no != 1) {
        std::cerr << "[ERROR] tracker_no must be 0 or 1, got: " << argv[2] << std::endl;
        print_usage(argv[0]);
        return 1;
    }

    // --- Step 3: Parse the tracker info file ---
    // We pass an empty vector by reference; parse_tracker_info fills it.
    std::vector<TrackerInfo> trackers;
    if (!parse_tracker_info(argv[1], trackers)) {
        // Error message already printed inside parse_tracker_info
        return 1;
    }

    // --- Step 4: Find THIS tracker's own info based on tracker_no ---
    // We look for the entry in the list whose tracker_id matches our tracker_no.
    TrackerInfo my_info;
    bool found = false;
    for (const auto& t : trackers) {
        if (t.tracker_id == tracker_no) {
            my_info = t;
            found = true;
            break;
        }
    }

    if (!found) {
        std::cerr << "[ERROR] No entry for tracker_no " << tracker_no
                  << " in " << argv[1] << std::endl;
        return 1;
    }

    // --- Step 5: Print what we parsed (debugging aid, we'll remove later) ---
    std::cout << "[INFO] This is Tracker " << tracker_no << std::endl;
    std::cout << "[INFO] Will listen on " << my_info.ip
              << ":" << my_info.port << std::endl;

    std::cout << "[INFO] Known trackers:" << std::endl;
    for (const auto& t : trackers) {
        std::cout << "  Tracker " << t.tracker_id
                  << " -> " << t.ip << ":" << t.port << std::endl;
    }

    std::cout << "[INFO] Ready to start. (networking not yet implemented)" << std::endl;

    return 0;
}