#pragma once

#include <memory>
#include <string>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <mutex>
#include <cstring>

namespace tgproxy {

// Global logger state
extern std::ofstream log_file;
extern bool verbose_mode;
extern std::mutex log_mutex;

class Logger {
public:
    static void init(const std::string& log_file, bool verbose);
    static void shutdown();
    
    template<typename... Args>
    static void info(const char* fmt, Args&&... args) {
        log_impl("INFO", fmt, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    static void debug(const char* fmt, Args&&... args) {
        if (!verbose_mode) return;
        log_impl("DEBUG", fmt, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    static void warn(const char* fmt, Args&&... args) {
        log_impl("WARN", fmt, std::forward<Args>(args)...);
    }
    
    template<typename... Args>
    static void error(const char* fmt, Args&&... args) {
        log_impl("ERROR", fmt, std::forward<Args>(args)...);
    }

private:
    template<typename... Args>
    static void log_impl(const char* level, const char* fmt, Args&&... args) {
        std::lock_guard<std::mutex> lock(log_mutex);
        char buffer[1024];
        snprintf(buffer, sizeof(buffer), fmt, std::forward<Args>(args)...);
        
        auto now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &now);
#else
        localtime_r(&now, &tm);
#endif
        std::ostringstream oss;
        oss << std::put_time(&tm, "%H:%M:%S");
        std::string msg = oss.str() + "  " + level + "   " + buffer;
        
        if (std::strcmp(level, "ERROR") == 0) {
            std::cerr << msg << std::endl;
        } else {
            std::cout << msg << std::endl;
        }
        
        if (log_file.is_open()) {
            log_file << msg << std::endl;
            log_file.flush();
        }
    }
};

} // namespace tgproxy
