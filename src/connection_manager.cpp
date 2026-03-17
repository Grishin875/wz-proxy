#include "connection_manager.h"
#include "logger.h"
#include "mtproto.h"

namespace tgproxy {

ConnectionPool::ConnectionPool(boost::asio::io_context& io_context)
    : io_context_(io_context)
    , strand_(boost::asio::make_strand(io_context))
{
}

void ConnectionPool::async_get(int dc, bool is_media,
                               const std::string& target_ip,
                               const std::vector<std::string>& domains,
                               GetCallback callback) {
    PoolKey key = {dc, is_media};
    auto now = std::chrono::steady_clock::now();
    
    auto& bucket = idle_connections_[key];
    
    // Try to get from pool
    while (!bucket.empty()) {
        auto entry = bucket.back();
        bucket.pop_back();
        
        auto age = std::chrono::duration<double>(now - entry.created).count();
        
        if (age > max_age_ || !entry.ws->is_open()) {
            // Too old or closed, discard
            continue;
        }
        
        Logger::debug("Pool hit for DC%d%s (age=%.1fs, left=%zu)",
                     dc, is_media ? "m" : "", age, bucket.size());
        
        schedule_refill(key, target_ip, domains);
        callback(entry.ws);
        return;
    }
    
    // Pool miss - create new connection
    Logger::debug("Pool miss for DC%d%s", dc, is_media ? "m" : "");
    
    connect_one(target_ip, domains, boost::asio::bind_executor(strand_,
                [this, callback, key, target_ip, domains](
                std::shared_ptr<WebSocketClient> ws) {
        if (ws) {
            callback(ws);
            schedule_refill(key, target_ip, domains);
        } else {
            callback(nullptr);
        }
    }));
}

void ConnectionPool::schedule_refill(PoolKey key, const std::string& target_ip,
                                    const std::vector<std::string>& domains) {
    if (refilling_.count(key)) {
        return;
    }
    
    refilling_.insert(key);
    
    boost::asio::post(strand_, [this, key, target_ip, domains]() {
        do_refill(key, target_ip, domains);
    });
}

void ConnectionPool::do_refill(PoolKey key, const std::string& target_ip,
                              const std::vector<std::string>& domains) {
    auto& bucket = idle_connections_[key];
    size_t needed = pool_size_ > bucket.size() ? pool_size_ - bucket.size() : 0;
    
    if (needed == 0) {
        refilling_.erase(key);
        return;
    }
    
    auto completed = std::make_shared<size_t>(0);
    
    for (size_t i = 0; i < needed; ++i) {
        connect_one(target_ip, domains, boost::asio::bind_executor(strand_,
                    [this, key, needed, completed](
                    std::shared_ptr<WebSocketClient> ws) {
            if (ws) {
                PoolEntry entry;
                entry.ws = ws;
                entry.created = std::chrono::steady_clock::now();
                idle_connections_[key].push_back(entry);
            }
            
            (*completed)++;
            if (*completed == needed) {
                Logger::debug("Pool refilled DC%d%s: %zu ready",
                            key.first, key.second ? "m" : "",
                            idle_connections_[key].size());
                refilling_.erase(key);
            }
        }));
    }
}

void ConnectionPool::connect_one(const std::string& target_ip,
                                const std::vector<std::string>& domains,
                                std::function<void(std::shared_ptr<WebSocketClient>)> callback) {
    if (domains.empty()) {
        callback(nullptr);
        return;
    }
    
    auto ws = std::make_shared<WebSocketClient>(io_context_);
    auto try_next = std::make_shared<size_t>(0);
    
    // Use shared_ptr to break the self-capture cycle
    auto attempt = std::make_shared<std::function<void()>>();
    *attempt = [this, ws, target_ip, domains, try_next, callback, weak_attempt = std::weak_ptr<std::function<void()>>(attempt)]() {
        if (*try_next >= domains.size()) {
            callback(nullptr);
            return;
        }
        
        std::string domain = domains[(*try_next)++];
        
        ws->async_connect(target_ip, domain, "/apiws",
            [ws, callback, weak_attempt](const boost::system::error_code& ec) {
                if (ec) {
                    if (auto a = weak_attempt.lock()) (*a)();
                    else callback(nullptr);
                } else {
                    callback(ws);
                }
            });
    };
    
    (*attempt)();
}

void ConnectionPool::warmup(const std::map<int, std::string>& dc_opt) {
    Logger::info("Starting connection pool warmup for %zu DC(s)", dc_opt.size());
    
    for (const auto& [dc, target_ip] : dc_opt) {
        if (target_ip.empty()) continue;
        
        for (bool is_media : {false, true}) {
            auto domains = get_ws_domains(dc, is_media);
            PoolKey key = {dc, is_media};
            schedule_refill(key, target_ip, domains);
        }
    }
}

} // namespace tgproxy
