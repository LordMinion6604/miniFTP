CXX = g++
CXXFLAGS = -std=c++17 -pthread -Wall -Wextra -O2

SERVER = ftp_server
CLIENT = ftp_client

SRC_DIR = src

all: $(SERVER) $(CLIENT)

$(SERVER): $(SRC_DIR)/ftp_server.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

$(CLIENT): $(SRC_DIR)/ftp_client.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

clean:
	rm -f $(SERVER) $(CLIENT)
