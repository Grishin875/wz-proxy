#pragma once

#include "socks5_server.h"
#include "websocket_client.h"
#include "mtproto.h"
#include <boost/asio.hpp>
#include <memory>
#include <map>
#include <set>
#include <chrono>

namespace tgproxy {

class ConnectionPool; // forward declaration

struct Stats {
    uint64_t connections_total = 0;
    uint64_t connections_ws = 0;
    uint64_t connections_tcp_fallback = 0;
    uint64_t connections_http_rejected = 0;
    uint64_t connections_passthrough = 0;
    uint64_t ws_errors = 0;
    uint64_t bytes_up = 0;
    uint64_t bytes_down = 0;
    uint64_t pool_hits = 0;
    uint64_t pool_misses = 0;
    
    std::string summary() const;
};

class ProxyLogic {
public:
    using Strand = boost::asio::strand<boost::asio::io_context::executor_type>;

    ProxyLogic(boost::asio::io_context& io_context, const std::map<int, std::string>& dc_opt,
               ConnectionPool* pool = nullptr);
    
    // Must be called via strand to ensure thread safety.
    // Use dispatch_connection() from external threads.
    void handle_connection(std::shared_ptr<Socks5Session> session, const Socks5Request& req);

    // Thread-safe entry point: dispatches handle_connection through the strand.
    void dispatch_connection(std::shared_ptr<Socks5Session> session, const Socks5Request& req) {
        boost::asio::dispatch(strand_,
            [this, session, req]() { handle_connection(session, req); });
    }
    
    const Stats& stats() const { return stats_; }
    std::set<std::pair<int, bool>> get_blacklist() const { return ws_blacklist_; }

private:
    void handle_telegram_connection(std::shared_ptr<Socks5Session> session, 
                                    const Socks5Request& req,
                                    const std::vector<uint8_t>& init_packet);

    void do_ws_connect(std::shared_ptr<Socks5Session> session,
                       const Socks5Request& req,
                       const std::vector<uint8_t>& init,
                       int dc, bool is_media,
                       const std::string& target_ip,
                       const std::vector<std::string>& domains,
                       std::pair<int,bool> dc_key,
                       bool init_patched);
    
    void handle_passthrough(std::shared_ptr<Socks5Session> session, const Socks5Request& req);

    void tcp_fallback(std::shared_ptr<Socks5Session> session,
                     const Socks5Request& req,
                     const std::vector<uint8_t>& init);
    
    void bridge_ws(std::shared_ptr<Socks5Session> session,
                  std::shared_ptr<WebSocketClient> ws,
                  const std::vector<uint8_t>& init_packet,
                  int dc, bool is_media,
                  std::shared_ptr<MsgSplitter> splitter = nullptr);
    
    void bridge_tcp(std::shared_ptr<Socks5Session> session,
                   tcp::socket remote_socket,
                   const std::vector<uint8_t>& init_packet);
    
    bool is_dc_in_cooldown(int dc, bool is_media);
    void set_dc_cooldown(int dc, bool is_media, double seconds);
    void blacklist_dc(int dc, bool is_media);
    
    boost::asio::io_context& io_context_;
    Strand strand_;
    std::map<int, std::string> dc_opt_;
    std::set<std::pair<int, bool>> ws_blacklist_;
    std::map<std::pair<int, bool>, std::chrono::steady_clock::time_point> dc_fail_until_;
    Stats stats_;
    ConnectionPool* pool_ = nullptr;
    
    static constexpr double DC_FAIL_COOLDOWN = 60.0; // seconds
};

} // namespace tgproxy
