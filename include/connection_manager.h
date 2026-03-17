#pragma once

#include "websocket_client.h"
#include <boost/asio.hpp>
#include <memory>
#include <map>
#include <vector>
#include <set>
#include <chrono>

namespace tgproxy {

class ConnectionPool {
public:
    ConnectionPool(boost::asio::io_context& io_context);
    ~ConnectionPool() { clear(); }
    
    using GetCallback = std::function<void(std::shared_ptr<WebSocketClient>)>;
    
    void async_get(int dc, bool is_media, 
                   const std::string& target_ip,
                   const std::vector<std::string>& domains,
                   GetCallback callback);
    
    void warmup(const std::map<int, std::string>& dc_opt);
    
    void clear() {
        idle_connections_.clear();
        refilling_.clear();
    }
    
    void set_pool_size(size_t size) { pool_size_ = size; }
    void set_max_age(double seconds) { max_age_ = seconds; }

private:
    struct PoolEntry {
        std::shared_ptr<WebSocketClient> ws;
        std::chrono::steady_clock::time_point created;
    };
    
    using PoolKey = std::pair<int, bool>;
    
    void schedule_refill(PoolKey key, const std::string& target_ip,
                        const std::vector<std::string>& domains);
    
    void do_refill(PoolKey key, const std::string& target_ip,
                   const std::vector<std::string>& domains);
    
    void connect_one(const std::string& target_ip,
                    const std::vector<std::string>& domains,
                    std::function<void(std::shared_ptr<WebSocketClient>)> callback);
    
    boost::asio::io_context& io_context_;
    boost::asio::strand<boost::asio::io_context::executor_type> strand_;
    std::map<PoolKey, std::vector<PoolEntry>> idle_connections_;
    std::set<PoolKey> refilling_;
    size_t pool_size_ = 4;
    double max_age_ = 120.0;
};

} // namespace tgproxy
