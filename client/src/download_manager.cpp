#include "download_manager.h"
#include "peer_client.h"
#include "peer_server.h"   // register_seeding_file
#include "sha1.h"
#include "file_ops.h"

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <mutex>
#include <pthread.h>

// ── Download status tracking ───────────────────────────────────
// We keep a global list of downloads so show_downloads() can print them.
enum DownloadStatus { IN_PROGRESS, COMPLETED, FAILED };

struct DownloadRecord {
    std::string file_name;
    std::string dest_path;
    int total_pieces;
    int completed_pieces;   // protected by its own mutex
    DownloadStatus status;
    std::mutex piece_mutex; // protects completed_pieces and status
};

// Global download list
static std::vector<DownloadRecord*> g_downloads;
static std::mutex g_downloads_mutex;

void show_downloads() {
    std::lock_guard<std::mutex> lock(g_downloads_mutex);

    if (g_downloads.empty()) {
        std::cout << "No downloads." << std::endl;
        return;
    }

    for (const auto* rec : g_downloads) {
        // Lock piece_mutex briefly to read progress
        // We use try_lock to avoid blocking the display
        const_cast<DownloadRecord*>(rec)->piece_mutex.lock();

        std::string status_str;
        if (rec->status == COMPLETED)
            // Format from PDF: [C] [group_id] filename
            // We store group info in file_name for display
            status_str = "[C] " + rec->file_name;
        else if (rec->status == FAILED)
            status_str = "[F] " + rec->file_name;
        else
            status_str = "[D] " + rec->file_name
                       + " [" + std::to_string(rec->completed_pieces)
                       + "/" + std::to_string(rec->total_pieces)
                       + " pieces]";

        const_cast<DownloadRecord*>(rec)->piece_mutex.unlock();
        std::cout << status_str << std::endl;
    }
}

// ── Args passed to the download thread ────────────────────────
struct DownloadArgs {
    std::string file_name;
    long long   file_size;
    std::string file_hash;
    std::vector<std::string> piece_hashes;
    std::vector<SeederInfo>  seeders;
    std::string dest_path;
    DownloadRecord* record;  // for progress tracking
};

// ── Per-piece download thread args ────────────────────────────
struct PieceArgs {
    int piece_index;
    std::string expected_hash;
    std::vector<SeederInfo> seeders;   // try each seeder in order
    std::string file_name;
    std::vector<unsigned char>* result;  // where to store downloaded bytes
    int* success;
    std::mutex* result_mutex;
};

// ── Download one piece, trying seeders in order ───────────────
static void* download_piece_thread(void* arg) {
    PieceArgs* pa = (PieceArgs*)arg;

    // Try each seeder until one works
    for (const auto& seeder : pa->seeders) {
        std::vector<unsigned char> piece_data;
        bool ok = download_piece(seeder.ip, seeder.port,
                                 pa->file_name,
                                 pa->piece_index,
                                 pa->expected_hash,
                                 piece_data);
        if (ok) {
            std::lock_guard<std::mutex> lock(*pa->result_mutex);
            *pa->result = std::move(piece_data);
            *pa->success = true;
            delete pa;
            return nullptr;
        }
        std::cerr << "[DOWNLOAD] Piece " << pa->piece_index
                  << " failed from " << seeder.ip << ":" << seeder.port
                  << ", trying next seeder..." << std::endl;
    }

    // All seeders failed for this piece
    *pa->success = false;
    delete pa;
    return nullptr;
}

// ── Main download orchestration thread ────────────────────────
static void* download_thread(void* arg) {
    DownloadArgs* da = (DownloadArgs*)arg;
    int piece_count = (int)da->piece_hashes.size();

    std::cout << "[DOWNLOAD] Starting: " << da->file_name
              << " (" << piece_count << " pieces, "
              << da->seeders.size() << " seeders)" << std::endl;

    // Allocate storage for all pieces
    // piece_data[i] will hold the bytes for piece i
    std::vector<std::vector<unsigned char>> piece_data(piece_count);
    std::vector<int>     piece_success(piece_count, 0); 
    std::vector<std::mutex*> piece_mutexes(piece_count);
    for (int i = 0; i < piece_count; i++)
        piece_mutexes[i] = new std::mutex();

    // Spawn one thread per piece for parallel download
    // Each thread picks the best available seeder
    std::vector<pthread_t> threads(piece_count);

    for (int i = 0; i < piece_count; i++) {
        // Round-robin seeder selection:
        // piece 0 -> seeder 0, piece 1 -> seeder 1, etc.
        // This spreads load across all available seeders.
        std::vector<SeederInfo> ordered_seeders;
        int seeder_count = (int)da->seeders.size();
        for (int j = 0; j < seeder_count; j++) {
            ordered_seeders.push_back(
                da->seeders[(i + j) % seeder_count]);
        }

        PieceArgs* pa = new PieceArgs{
            i,
            da->piece_hashes[i],
            ordered_seeders,
            da->file_name,
            &piece_data[i],
            &piece_success[i],
            piece_mutexes[i]
        };

        pthread_create(&threads[i], nullptr, download_piece_thread, pa);
    }

    // Wait for all piece threads to finish
    for (int i = 0; i < piece_count; i++) {
        pthread_join(threads[i], nullptr);

        // Update progress after each piece completes
        {
            std::lock_guard<std::mutex> lock(da->record->piece_mutex);
            if (piece_success[i])
                da->record->completed_pieces++;
        }
    }

    // Check all pieces succeeded
    bool all_ok = true;
    for (int i = 0; i < piece_count; i++) {
        if (piece_success[i]==0) {
            std::cerr << "[DOWNLOAD] Piece " << i << " failed!" << std::endl;
            all_ok = false;
        }
    }

    if (!all_ok) {
        std::lock_guard<std::mutex> lock(da->record->piece_mutex);
        da->record->status = FAILED;
        std::cerr << "[DOWNLOAD] FAILED: " << da->file_name << std::endl;
        // Cleanup
        for (auto* m : piece_mutexes) delete m;
        delete da;
        return nullptr;
    }

    // --- Assemble pieces into the output file ---
    // Open destination file for writing in binary mode
    std::ofstream out(da->dest_path, std::ios::binary);
    if (!out.is_open()) {
        std::cerr << "[DOWNLOAD] Cannot create output file: "
                  << da->dest_path << std::endl;
        da->record->status = FAILED;
        for (auto* m : piece_mutexes) delete m;
        delete da;
        return nullptr;
    }

    for (int i = 0; i < piece_count; i++) {
        out.write(reinterpret_cast<const char*>(piece_data[i].data()),
                  piece_data[i].size());
    }
    out.close();

    // --- Verify whole-file hash ---
    // Re-read the assembled file and check against the expected hash
    FileMetadata verify_meta;
    if (compute_file_metadata(da->dest_path, verify_meta) &&
        verify_meta.file_hash == da->file_hash) {
        std::cout << "[DOWNLOAD] COMPLETE: " << da->file_name
                  << " -> " << da->dest_path << std::endl;
        std::lock_guard<std::mutex> lock(da->record->piece_mutex);
        da->record->status = COMPLETED;

        // Register ourselves as a seeder for this file
        register_seeding_file(da->file_name, da->dest_path);

    } else {
        std::cerr << "[DOWNLOAD] WHOLE FILE HASH MISMATCH: "
                  << da->file_name << std::endl;
        std::lock_guard<std::mutex> lock(da->record->piece_mutex);
        da->record->status = FAILED;
    }

    for (auto* m : piece_mutexes) delete m;
    delete da;
    return nullptr;
}

// ── Parse tracker response and kick off download ──────────────
void start_download(const std::string& tracker_response,
                    const std::string& dest_path) {

    // Parse the multi-line tracker response
    // Lines:
    //   FILE_NAME <name>
    //   FILE_SIZE <bytes>
    //   FILE_HASH <hash>
    //   PIECE_COUNT <n>
    //   PIECE_HASHES <h0> <h1> ...
    //   SEEDER_COUNT <m>
    //   SEEDER <ip> <port>  (repeated m times)

    DownloadArgs* da = new DownloadArgs();
    da->dest_path = dest_path;

    std::istringstream iss(tracker_response);
    std::string line;

    while (std::getline(iss, line)) {
        if (line.empty()) continue;

        std::istringstream lss(line);
        std::string key;
        lss >> key;

        if (key == "FILE_NAME")  { lss >> da->file_name; }
        else if (key == "FILE_SIZE")  { lss >> da->file_size; }
        else if (key == "FILE_HASH")  { lss >> da->file_hash; }
        else if (key == "PIECE_COUNT") {
            int n; lss >> n;
            // piece hashes come on next line
        }
        else if (key == "PIECE_HASHES") {
            std::string h;
            while (lss >> h) da->piece_hashes.push_back(h);
        }
        else if (key == "SEEDER_COUNT") {
            // just informational
        }
        else if (key == "SEEDER") {
            SeederInfo s;
            lss >> s.ip >> s.port;
            da->seeders.push_back(s);
        }
    }

    if (da->file_name.empty() || da->seeders.empty()) {
        std::cerr << "[DOWNLOAD] Failed to parse tracker response" << std::endl;
        delete da;
        return;
    }

    // Create download record for progress tracking
    DownloadRecord* rec = new DownloadRecord();
    rec->file_name        = da->file_name;
    rec->dest_path        = dest_path;
    rec->total_pieces     = (int)da->piece_hashes.size();
    rec->completed_pieces = 0;
    rec->status           = IN_PROGRESS;
    da->record = rec;

    {
        std::lock_guard<std::mutex> lock(g_downloads_mutex);
        g_downloads.push_back(rec);
    }

    // Start download in background thread so command loop stays responsive
    pthread_t t;
    pthread_create(&t, nullptr, download_thread, da);
    pthread_detach(t);

    std::cout << "[DOWNLOAD] Started background download: "
              << da->file_name << std::endl;
}