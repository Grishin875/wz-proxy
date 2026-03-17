#include "utils.h"
#include "config.h"
#include "logger.h"
#include <fstream>
#include <filesystem>
#include <cstdlib>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <tlhelp32.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#endif

namespace tgproxy {

InstanceLock::InstanceLock() {
    std::string app_dir = get_app_data_dir();
    
#ifdef _WIN32
    DWORD pid = GetCurrentProcessId();
#else
    pid_t pid = getpid();
#endif
    
    lock_file_path_ = app_dir + "/" + std::to_string(pid) + ".lock";
}

InstanceLock::~InstanceLock() {
    release();
}

bool InstanceLock::acquire() {
    if (acquired_) return true;
    
    std::string app_dir = get_app_data_dir();
    
    // Clean up stale lock files
    try {
        for (const auto& entry : std::filesystem::directory_iterator(app_dir)) {
            if (entry.path().extension() == ".lock") {
                std::string filename = entry.path().stem().string();
                
                try {
                    int pid = std::stoi(filename);
                    
                    // Check if process is running
                    bool is_running = false;
                    
#ifdef _WIN32
                    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
                    if (process) {
                        DWORD exit_code;
                        if (GetExitCodeProcess(process, &exit_code)) {
                            is_running = (exit_code == STILL_ACTIVE);
                        }
                        CloseHandle(process);
                    }
#else
                    is_running = (kill(pid, 0) == 0);
#endif
                    
                    if (!is_running) {
                        std::filesystem::remove(entry.path());
                        Logger::debug("Removed stale lock file: %s", entry.path().string().c_str());
                    } else {
                        Logger::warn("Another instance is running (PID: %d)", pid);
                        return false;
                    }
                } catch (...) {
                    // Invalid lock file, remove it
                    std::filesystem::remove(entry.path());
                }
            }
        }
    } catch (const std::exception& e) {
        Logger::error("Failed to clean lock files: %s", e.what());
    }
    
    // Create our lock file
    try {
        std::ofstream lock_file(lock_file_path_);
        if (!lock_file) {
            Logger::error("Failed to create lock file: %s", lock_file_path_.c_str());
            return false;
        }
        
#ifdef _WIN32
        lock_file << GetCurrentProcessId() << std::endl;
#else
        lock_file << getpid() << std::endl;
#endif
        
        lock_file.close();
        acquired_ = true;
        Logger::debug("Lock acquired: %s", lock_file_path_.c_str());
        return true;
    } catch (const std::exception& e) {
        Logger::error("Failed to acquire lock: %s", e.what());
        return false;
    }
}

void InstanceLock::release() {
    if (!acquired_) return;
    
    try {
        std::filesystem::remove(lock_file_path_);
        acquired_ = false;
        Logger::debug("Lock released: %s", lock_file_path_.c_str());
    } catch (const std::exception& e) {
        Logger::error("Failed to release lock: %s", e.what());
    }
}

bool InstanceLock::is_another_instance_running() {
    std::string app_dir = get_app_data_dir();
    
    try {
        for (const auto& entry : std::filesystem::directory_iterator(app_dir)) {
            if (entry.path().extension() == ".lock") {
                std::string filename = entry.path().stem().string();
                
                try {
                    int pid = std::stoi(filename);
                    
#ifdef _WIN32
                    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
                    if (process) {
                        DWORD exit_code;
                        if (GetExitCodeProcess(process, &exit_code)) {
                            if (exit_code == STILL_ACTIVE) {
                                CloseHandle(process);
                                return true;
                            }
                        }
                        CloseHandle(process);
                    }
#else
                    if (kill(pid, 0) == 0) {
                        return true;
                    }
#endif
                } catch (...) {
                    continue;
                }
            }
        }
    } catch (...) {
        return false;
    }
    
    return false;
}

bool is_ipv6_enabled() {
#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return false;
    }
#endif
    
    // Try to create IPv6 socket
    int sock = socket(AF_INET6, SOCK_STREAM, 0);
    if (sock < 0) {
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    
    // Try to bind to ::1
    struct sockaddr_in6 addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    addr.sin6_addr = in6addr_loopback;
    addr.sin6_port = 0;
    
    int result = bind(sock, (struct sockaddr*)&addr, sizeof(addr));
    
#ifdef _WIN32
    closesocket(sock);
    WSACleanup();
#else
    close(sock);
#endif
    
    return (result == 0);
}

bool should_show_ipv6_warning() {
    std::string marker_path = get_app_data_dir() + "/.ipv6_warned";
    return !std::filesystem::exists(marker_path) && is_ipv6_enabled();
}

void mark_ipv6_warning_shown() {
    std::string marker_path = get_app_data_dir() + "/.ipv6_warned";
    try {
        std::ofstream marker(marker_path);
        marker.close();
    } catch (const std::exception& e) {
        Logger::error("Failed to create IPv6 warning marker: %s", e.what());
    }
}

} // namespace tgproxy
