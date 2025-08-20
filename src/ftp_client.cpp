// ftp_client.cpp
// Build: g++ -std=c++17 ftp_client.cpp -o ftp_client -pthread

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using u64 = uint64_t;
static const int BUF = 64 * 1024;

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

int main(int argc, char **argv) {
    const char *server_ip = "127.0.0.1";
    int port = 2121;
    if (argc >= 2)
        server_ip = argv[1];
    if (argc >= 3)
        port = std::stoi(argv[2]);

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in serv{};
    serv.sin_family = AF_INET;
    serv.sin_port = htons(port);
    inet_pton(AF_INET, server_ip, &serv.sin_addr);

    if (connect(sock, (sockaddr *)&serv, sizeof(serv)) < 0) {
        perror("connect");
        return 1;
    }
    std::cout << "[*] Connected to " << server_ip << ":" << port << "\n";

    std::string line;
    while (true) {
        std::cout << "ftp> ";
        if (!std::getline(std::cin, line))
            break;
        if (line.empty())
            continue;

        std::istringstream iss(line);
        std::string cmd;
        iss >> cmd;
        if (cmd == "QUIT") {
            std::string q = "QUIT\n";
            send_all(sock, q.data(), q.size());
            break;
        } else if (cmd == "GET") {
            std::string fname;
            iss >> fname;
            std::string req = "GET " + fname + "\n";
            send_all(sock, req.data(), req.size());

            std::string resp;
            if (!recv_line(sock, resp))
                break;
            if (resp != "OK") {
                std::cout << "[!] Server response: " << resp << "\n";
                continue;
            }
            std::string size_line;
            if (!recv_line(sock, size_line))
                break;
            u64 sz = std::stoull(size_line);

            std::ofstream ofs(fname, std::ios::binary | std::ios::trunc);
            if (!ofs) {
                std::cerr << "cannot open " << fname << "\n";
                continue;
            }

            std::vector<char> buffer(BUF);
            u64 remaining = sz;
            while (remaining) {
                size_t toread = (size_t)std::min<u64>(BUF, remaining);
                if (!recv_n(sock, buffer.data(), toread)) {
                    std::cerr << "recv failed\n";
                    goto client_done;
                }
                ofs.write(buffer.data(), toread);
                remaining -= toread;
            }
            ofs.close();
            std::cout << "[+] Received " << fname << " (" << sz << " bytes)\n";
        } else if (cmd == "PUT") {
            std::string fname;
            iss >> fname;
            std::ifstream ifs(fname, std::ios::binary | std::ios::ate);
            if (!ifs) {
                std::cerr << "cannot open " << fname << "\n";
                continue;
            }
            u64 sz = (u64)ifs.tellg();
            ifs.seekg(0);

            std::ostringstream header;
            header << "PUT " << fname << "\n" << sz << "\n";
            std::string h = header.str();
            send_all(sock, h.data(), h.size());

            std::vector<char> buffer(BUF);
            while (ifs) {
                ifs.read(buffer.data(), buffer.size());
                std::streamsize r = ifs.gcount();
                if (r > 0) {
                    if (send_all(sock, buffer.data(), (size_t)r) <= 0) {
                        std::cerr << "send failed\n";
                        goto client_done;
                    }
                }
            }
            // wait for OK/ERR
            std::string resp;
            if (!recv_line(sock, resp))
                break;
            std::cout << "[*] Server: " << resp << "\n";
        } else {
            std::cout << "commands: GET <file>, PUT <file>, QUIT\n";
        }
    }

client_done:
    close(sock);
    return 0;
}
