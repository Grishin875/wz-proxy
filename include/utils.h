#pragma once

#include <string>
#include <memory>

namespace tgproxy {

// Single instance lock
class InstanceLock {
public:
    InstanceLock();
    ~InstanceLock();
    
    bool acquire();
    void release();
    
    static bool is_another_instance_running();

private:
    std::string lock_file_path_;
    bool acquired_ = false;
};

// IPv6 detection
bool is_ipv6_enabled();
bool should_show_ipv6_warning();
void mark_ipv6_warning_shown();

} // namespace tgproxy
