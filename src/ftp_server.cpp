// ftp_server.cpp
// Build: g++ -std=c++17 ftp_server.cpp -o ftp_server -pthread

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;
using u64 = uint64_t;

static const int BACKLOG = 8;
static const int DEFAULT_PORT = 2121;

ssize_t send_all(int sock, const void *data, size_t len) {
    const char *p = (const char *)data;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(sock, p + sent, len - sent, 0);
        if (n <= 0)
            return n;
        sent += n;
    }
    return (ssize_t)sent;
}

bool recv_line(int sock, std::string &out) {
    out.clear();
    char c;
    while (true) {
        ssize_t n = recv(sock, &c, 1, 0);
        if (n <= 0)
            return false;
        if (c == '\n')
            break;
        out.push_back(c);
    }
    return true;
}

bool recv_n(int sock, char *buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        ssize_t r = recv(sock, buf + got, n - got, 0);
        if (r <= 0)
            return false;
        got += (size_t)r;
    }
    return true;
}

std::unordered_map<std::string, std::mutex> file_mutexes;
std::mutex map_mutex;

std::mutex &get_mutex_for(const std::string &fname) {
    std::lock_guard<std::mutex> lk(map_mutex);
    return file_mutexes[fname]; // default-constructs if missing
}

void handle_client(int client_fd, std::string storage_dir) {
    std::cout << "[+] New client handler thread: fd=" << client_fd << "\n";
    while (true) {
        std::string cmdline;
        if (!recv_line(client_fd, cmdline))
            break;
        if (cmdline.empty())
            continue;

        std::istringstream iss(cmdline);
        std::string cmd;
        iss >> cmd;
        if (cmd == "QUIT") {
            break;
        } else if (cmd == "GET") {
            std::string fname;
            iss >> fname;
            fs::path fpath = fs::path(storage_dir) / fname;
            if (!fs::exists(fpath) || !fs::is_regular_file(fpath)) {
                send_all(client_fd, "ERR\n", 4);
                continue;
            }
            u64 sz = fs::file_size(fpath);
            std::ostringstream header;
            header << "OK\n" << sz << "\n";
            std::string h = header.str();
            if (send_all(client_fd, h.data(), h.size()) <= 0)
                break;

            // send file content
            std::ifstream ifs(fpath, std::ios::binary);
            if (!ifs) {
                send_all(client_fd, "ERR\n", 4);
                continue;
            }

            const size_t BUF = 64 * 1024;
            std::vector<char> buffer(BUF);
            while (ifs) {
                ifs.read(buffer.data(), buffer.size());
                std::streamsize r = ifs.gcount();
                if (r > 0) {
                    if (send_all(client_fd, buffer.data(), (size_t)r) <= 0) {
                        goto client_done;
                    }
                }
            }
        } else if (cmd == "PUT") {
            std::string fname;
            iss >> fname;
            // read size line
            std::string size_line;
            if (!recv_line(client_fd, size_line))
                break;
            u64 sz = 0;
            try {
                sz = std::stoull(size_line);
            } catch (...) {
                send_all(client_fd, "ERR\n", 4);
                continue;
            }

            fs::path fpath = fs::path(storage_dir) / fname;
            // write to temp then rename for atomicity
            fs::path tmp = fpath;
            tmp += ".tmp";

            // per-file lock
            std::mutex &fmutex = get_mutex_for(fpath.string());
            std::lock_guard<std::mutex> lk(fmutex);

            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (!ofs) {
                send_all(client_fd, "ERR\n", 4);
                continue;
            }

            const size_t BUF = 64 * 1024;
            std::vector<char> buffer(BUF);
            u64 remaining = sz;
            while (remaining) {
                size_t toread = (size_t)std::min<u64>(BUF, remaining);
                if (!recv_n(client_fd, buffer.data(), toread)) {
                    goto client_done;
                }
                ofs.write(buffer.data(), toread);
                remaining -= toread;
            }
            ofs.close();
            // atomic rename
            std::error_code ec;
            fs::rename(tmp, fpath, ec);
            if (ec) {
                send_all(client_fd, "ERR\n", 4);
            } else {
                send_all(client_fd, "OK\n", 3);
            }
        } else {
            // unknown
            send_all(client_fd, "ERR\n", 4);
        }
    }
client_done:
    std::cout << "[-] Client disconnected: fd=" << client_fd << "\n";
    close(client_fd);
}

int main(int argc, char **argv) {
    int port = DEFAULT_PORT;
    std::string storage_dir = "./server_storage";
    if (argc >= 2)
        port = std::stoi(argv[1]);
    if (argc >= 3)
        storage_dir = argv[2];

    fs::create_directories(storage_dir);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(server_fd, (sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    if (listen(server_fd, BACKLOG) < 0) {
        perror("listen");
        return 1;
    }

    std::cout << "[*] mini-ftp server listening on port " << port << "\n";
    while (true) {
        sockaddr_in client_addr;
        socklen_t clilen = sizeof(client_addr);
        int client_fd = accept(server_fd, (sockaddr *)&client_addr, &clilen);
        if (client_fd < 0) {
            if (errno == EINTR)
                continue;
            perror("accept");
            break;
        }
        // spawn thread
        std::thread t(handle_client, client_fd, storage_dir);
        t.detach();
    }

    close(server_fd);
    return 0;
}
