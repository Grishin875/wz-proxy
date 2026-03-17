#include "logger.h"

namespace tgproxy {

std::ofstream log_file;
bool verbose_mode = false;
std::mutex log_mutex;

void Logger::init(const std::string& log_path, bool verbose) {
    verbose_mode = verbose;
    log_file.open(log_path, std::ios::app);
}

void Logger::shutdown() {
    if (log_file.is_open()) {
        log_file.close();
    }
}

} // namespace tgproxy
