#include "config.h"
#include <fstream>
#include <sstream>
#include <filesystem>
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace tgproxy {

std::string get_app_data_dir() {
#ifdef _WIN32
    char path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, path))) {
        std::string app_dir = std::string(path) + "\\WzProxy";
        std::filesystem::create_directories(app_dir);
        return app_dir;
    }
#else
    const char* home = std::getenv("HOME");
    if (home) {
        std::string app_dir = std::string(home) + "/.config/WzProxy";
        std::filesystem::create_directories(app_dir);
        return app_dir;
    }
#endif
    return ".";
}

std::string get_config_path() {
    return get_app_data_dir() + "/config.json";
}

std::string get_log_path() {
    return get_app_data_dir() + "/proxy.log";
}

// Simple JSON parser/writer (minimal implementation)
bool Config::load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) return false;
    
    std::string line;
    std::vector<std::string> temp_dc_ip;
    while (std::getline(file, line)) {
        // Simple key-value parsing
        if (line.find("\"port\"") != std::string::npos) {
            size_t pos = line.find(":");
            if (pos != std::string::npos) {
                port = std::stoi(line.substr(pos + 1));
            }
        } else if (line.find("\"host\"") != std::string::npos) {
            size_t start = line.find("\"", line.find(":") + 1);
            size_t end = line.find("\"", start + 1);
            if (start != std::string::npos && end != std::string::npos) {
                host = line.substr(start + 1, end - start - 1);
            }
        } else if (line.find("\"verbose\"") != std::string::npos) {
            verbose = line.find("true") != std::string::npos;
        } else if (line.find("\"") != std::string::npos && line.find(":") != std::string::npos) {
            // DC IP entries
            size_t start = line.find("\"");
            size_t end = line.find("\"", start + 1);
            if (start != std::string::npos && end != std::string::npos) {
                std::string entry = line.substr(start + 1, end - start - 1);
                if (entry.find(":") != std::string::npos && entry[0] >= '0' && entry[0] <= '9') {
                    temp_dc_ip.push_back(entry);
                }
            }
        }
    }
    
    if (!temp_dc_ip.empty())
        dc_ip = temp_dc_ip;
    
    return true;
}

bool Config::save(const std::string& path) const {
    std::ofstream file(path);
    if (!file.is_open()) return false;
    
    file << "{\n";
    file << "  \"host\": \"" << host << "\",\n";
    file << "  \"port\": " << port << ",\n";
    file << "  \"dc_ip\": [\n";
    for (size_t i = 0; i < dc_ip.size(); ++i) {
        file << "    \"" << dc_ip[i] << "\"";
        if (i < dc_ip.size() - 1) file << ",";
        file << "\n";
    }
    file << "  ],\n";
    file << "  \"verbose\": " << (verbose ? "true" : "false") << "\n";
    file << "}\n";
    
    return true;
}

std::map<int, std::string> Config::parse_dc_mappings() const {
    std::map<int, std::string> result;
    for (const auto& entry : dc_ip) {
        size_t pos = entry.find(':');
        if (pos != std::string::npos) {
            int dc = std::stoi(entry.substr(0, pos));
            std::string ip = entry.substr(pos + 1);
            result[dc] = ip;
        }
    }
    return result;
}

} // namespace tgproxy
