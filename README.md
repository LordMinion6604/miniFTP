# MiniFTP++

A lightweight, multi-client, FTP-like server and client implemented in **C++17** using **TCP sockets** and `std::thread`.  
Supports **bidirectional file transfer** (`GET` and `PUT`) with per-file mutex locks for concurrency safety.

---

## Features
- Multi-client handling with **thread-per-connection** model
- Custom protocol over TCP for file upload/download
- **Per-file concurrency control** (safe simultaneous transfers)
- Minimal dependencies (only POSIX sockets + C++ standard library)

---

## Commands
| Command                | Description                             |
|------------------------|-----------------------------------------|
| `GET <filename>`       | Download file from server               |
| `PUT <filename>`       | Upload file to server                   |
| `QUIT`                 | Close connection                        |

---

## Build

### Requirements
- g++ (C++17 or later)
- POSIX environment (Linux/macOS/WSL)
- pthreads (for `std::thread`)

### Compile
```bash
g++ -std=c++17 ftp_server.cpp -o ftp_server -pthread
g++ -std=c++17 ftp_client.cpp -o ftp_client -pthread
