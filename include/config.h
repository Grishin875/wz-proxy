#pragma once

#include <string>
#include <vector>
#include <map>
#include <cstdint>

namespace tgproxy {

class Config {
public:
    std::string host = "127.0.0.1";
    uint16_t port = 1080;
    std::vector<std::string> dc_ip = {
        "1:149.154.175.205",
        "2:149.154.167.220",
        "3:149.154.175.205",
        "4:149.154.167.220",
        "5:91.108.56.165"
    };
    bool verbose = false;
    
    bool load(const std::string& path);
    bool save(const std::string& path) const;
    std::map<int, std::string> parse_dc_mappings() const;
};

std::string get_app_data_dir();
std::string get_config_path();
std::string get_log_path();

} // namespace tgproxy
