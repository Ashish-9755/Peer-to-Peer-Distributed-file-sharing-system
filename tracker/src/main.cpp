#include <iostream>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <pthread.h> // pthreads — POSIX thread API

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#include "tracker_info.h"
#include "server_socket.h"
#include "client_handler.h"
#include "sync.h"

int main(int argc, char *argv[])
{

    if (argc != 3)
    {
        print_usage(argv[0]);
        return 1;
    }

    int tracker_no = std::atoi(argv[2]);
    if (tracker_no != 0 && tracker_no != 1)
    {
        std::cerr << "[ERROR] tracker_no must be 0 or 1" << std::endl;
        return 1;
    }

    std::vector<TrackerInfo> trackers;
    if (!parse_tracker_info(argv[1], trackers))
        return 1;

    TrackerInfo my_info;
    bool found = false;
    for (const auto &t : trackers)
    {
        if (t.tracker_id == tracker_no)
        {
            my_info = t;
            found = true;
            break;
        }
    }
    if (!found)
    {
        std::cerr << "[ERROR] No entry for tracker_no " << tracker_no << std::endl;
        return 1;
    }

    std::cout << "[INFO] Starting Tracker " << tracker_no
              << " on " << my_info.ip << ":" << my_info.port << std::endl;

    int server_fd = create_server_socket(my_info.ip, my_info.port);
    if (server_fd < 0)
        return 1;

    // Start tracker-to-tracker sync in background
    start_sync(tracker_no, trackers);

    while (true)
    {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);

        int client_fd = accept(server_fd,
                               (struct sockaddr *)&client_addr,
                               &client_len);
        if (client_fd < 0)
        {
            std::cerr << "[ERROR] accept() failed: " << strerror(errno) << std::endl;
            continue;
        }

        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        std::cout << "[INFO] New connection from "
                  << client_ip << ":" << ntohs(client_addr.sin_port)
                  << " (fd=" << client_fd << ")" << std::endl;

        // --- Spawn a thread for this client ---
        // WHY heap-allocate the fd?
        // If we passed &client_fd directly, the main thread might overwrite
        // client_fd with the next connection before the new thread reads it.
        // Heap allocation gives each thread its own private copy of the fd.
        int *fd_ptr = new int(client_fd);

        pthread_t thread;
        // pthread_create(&thread, NULL, function, argument)
        //   &thread    = where to store the thread ID (we don't use it further)
        //   NULL       = default thread attributes (stack size, etc.)
        //   handle_client = the function the new thread will run
        //   fd_ptr     = argument passed to handle_client (the client fd)
        if (pthread_create(&thread, nullptr, handle_client, fd_ptr) != 0)
        {
            std::cerr << "[ERROR] pthread_create() failed: "
                      << strerror(errno) << std::endl;
            delete fd_ptr;
            close(client_fd);
            continue;
        }

        // pthread_detach: tells the OS to automatically clean up the thread
        // when it finishes, instead of us having to call pthread_join().
        // We detach because we don't need to wait for client threads to finish.
        pthread_detach(thread);
    }

    close(server_fd);
    return 0;
}