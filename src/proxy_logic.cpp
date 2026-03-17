#include "proxy_logic.h"
#include "connection_manager.h"
#include "logger.h"
#include <sstream>
#include <atomic>

namespace tgproxy {

std::string Stats::summary() const {
    std::ostringstream oss;
    oss << "total=" << connections_total
        << " ws=" << connections_ws
        << " tcp_fb=" << connections_tcp_fallback
        << " http_skip=" << connections_http_rejected
        << " pass=" << connections_passthrough
        << " err=" << ws_errors
        << " pool=" << pool_hits << "/" << (pool_hits + pool_misses)
        << " up=" << bytes_up << "B"
        << " down=" << bytes_down << "B";
    return oss.str();
}

ProxyLogic::ProxyLogic(boost::asio::io_context& io_context,
                       const std::map<int, std::string>& dc_opt,
                       ConnectionPool* pool)
    : io_context_(io_context)
    , strand_(boost::asio::make_strand(io_context))
    , dc_opt_(dc_opt)
    , pool_(pool)
{
}

bool ProxyLogic::is_dc_in_cooldown(int dc, bool is_media) {
    auto key = std::make_pair(dc, is_media);
    auto it = dc_fail_until_.find(key);
    if (it == dc_fail_until_.end()) return false;
    auto now = std::chrono::steady_clock::now();
    if (now < it->second) return true;
    dc_fail_until_.erase(it);
    return false;
}

void ProxyLogic::set_dc_cooldown(int dc, bool is_media, double seconds) {
    auto key = std::make_pair(dc, is_media);
    auto until = std::chrono::steady_clock::now() +
                 std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                     std::chrono::duration<double>(seconds));
    dc_fail_until_[key] = until;
    Logger::info("DC%d%s cooldown set for %.0f seconds",
                dc, is_media ? "m" : "", seconds);
}

void ProxyLogic::blacklist_dc(int dc, bool is_media) {
    auto key = std::make_pair(dc, is_media);
    ws_blacklist_.insert(key);
    Logger::warn("DC%d%s blacklisted for WebSocket (permanent)",
                dc, is_media ? "m" : "");
}

void ProxyLogic::handle_connection(std::shared_ptr<Socks5Session> session,
                                   const Socks5Request& req) {
    stats_.connections_total++;
    Logger::info("Connection to %s:%d", req.address.c_str(), req.port);

    if (!is_telegram_ip(req.address)) {
        stats_.connections_passthrough++;
        Logger::debug("Passthrough to %s:%d", req.address.c_str(), req.port);
        handle_passthrough(session, req);
        return;
    }

    Logger::debug("Waiting for init packet from Telegram client...");

    auto init_buffer = std::make_shared<std::vector<uint8_t>>(64);
    auto timer = std::make_shared<boost::asio::steady_timer>(io_context_);
    timer->expires_after(std::chrono::seconds(10));

    auto session_keeper = session;
    timer->async_wait(boost::asio::bind_executor(strand_,
        [session_keeper](const boost::system::error_code& ec) {
            if (!ec) {
                Logger::warn("Init packet read timeout - closing connection");
                try { session_keeper->socket().close(); } catch (...) {}
            }
        }));

    boost::asio::async_read(session->socket(), boost::asio::buffer(*init_buffer),
        boost::asio::bind_executor(strand_,
        [this, session, req, init_buffer, timer](const boost::system::error_code& ec, std::size_t bytes) {
            timer->cancel();
            if (ec) {
                Logger::debug("Failed to read init packet: %s", ec.message().c_str());
                return;
            }
            Logger::debug("Received init packet (%zu bytes)", bytes);
            if (init_buffer->size() >= 8) {
                std::string prefix8(init_buffer->begin(), init_buffer->begin() + 8);
                std::string prefix5(init_buffer->begin(), init_buffer->begin() + 5);
                std::string prefix4(init_buffer->begin(), init_buffer->begin() + 4);
                if (prefix5 == "POST " || prefix4 == "GET " ||
                    prefix5 == "HEAD " || prefix8 == "OPTIONS ") {
                    stats_.connections_http_rejected++;
                    Logger::debug("HTTP transport rejected");
                    return;
                }
            }
            handle_telegram_connection(session, req, *init_buffer);
        }));
}

void ProxyLogic::tcp_fallback(std::shared_ptr<Socks5Session> session,
                              const Socks5Request& req,
                              const std::vector<uint8_t>& init) {
    auto remote_socket = std::make_shared<tcp::socket>(io_context_);
    tcp::resolver resolver(io_context_);
    try {
        auto endpoints = resolver.resolve(req.address, std::to_string(req.port));
        boost::asio::async_connect(*remote_socket, endpoints,
            boost::asio::bind_executor(strand_,
            [this, session, remote_socket, init](const boost::system::error_code& ec, const tcp::endpoint&) {
                if (ec) {
                    Logger::error("TCP fallback connect failed: %s", ec.message().c_str());
                    return;
                }
                stats_.connections_tcp_fallback++;
                boost::asio::async_write(*remote_socket, boost::asio::buffer(init),
                    boost::asio::bind_executor(strand_,
                    [this, session, remote_socket](const boost::system::error_code& ec, std::size_t) {
                        if (!ec) bridge_tcp(session, std::move(*remote_socket), {});
                    }));
            }));
    } catch (const std::exception& e) {
        Logger::error("TCP fallback resolve failed: %s", e.what());
    }
}

void ProxyLogic::handle_telegram_connection(std::shared_ptr<Socks5Session> session,
                                            const Socks5Request& req,
                                            const std::vector<uint8_t>& init_packet) {
    auto [dc_opt, is_media] = extract_dc_from_init(init_packet);
    std::vector<uint8_t> init = init_packet;
    bool init_patched = false;

    if (!dc_opt.has_value()) {
        auto it = IP_TO_DC.find(req.address);
        if (it != IP_TO_DC.end()) {
            dc_opt = it->second.first;
            is_media = it->second.second;
            if (dc_opt_.count(dc_opt.value()) && !dc_opt_.at(dc_opt.value()).empty()) {
                init = patch_init_dc(init, is_media ? dc_opt.value() : -dc_opt.value());
                init_patched = true;
            }
        }
    }

    if (!dc_opt.has_value() || dc_opt_.find(dc_opt.value()) == dc_opt_.end()) {
        Logger::warn("Unknown DC for %s:%d, using TCP passthrough",
                    req.address.c_str(), req.port);
        tcp_fallback(session, req, init);
        return;
    }

    int dc = dc_opt.value();
    std::string target_ip = dc_opt_[dc];
    auto domains = get_ws_domains(dc, is_media);
    auto dc_key = std::make_pair(dc, is_media);

    if (ws_blacklist_.count(dc_key) || is_dc_in_cooldown(dc, is_media)) {
        Logger::debug("DC%d%s blacklisted/cooldown, using TCP fallback",
                     dc, is_media ? "m" : "");
        tcp_fallback(session, req, init);
        return;
    }

    Logger::info("DC%d%s -> trying WebSocket via %s",
                dc, is_media ? "m" : "", target_ip.c_str());

    // Try pool first (like Python _ws_pool.get())
    if (pool_) {
        pool_->async_get(dc, is_media, target_ip, domains,
            boost::asio::bind_executor(strand_,
            [this, session, ws_init = init, dc, is_media, req, target_ip, domains,
             dc_key, init_patched]
            (std::shared_ptr<WebSocketClient> ws) {
                if (ws) {
                    Logger::info("DC%d%s pool hit", dc, is_media ? "m" : "");
                    stats_.connections_ws++;
                    ws->async_send(ws_init, boost::asio::bind_executor(strand_,
                        [this, session, ws, ws_init, dc, is_media, init_patched]
                        (const boost::system::error_code& ec) {
                            if (ec) { Logger::error("Pool WS send init failed: %s", ec.message().c_str()); return; }
                            std::shared_ptr<MsgSplitter> splitter;
                            if (init_patched) {
                                try { splitter = std::make_shared<MsgSplitter>(ws_init); } catch (...) {}
                            }
                            bridge_ws(session, ws, ws_init, dc, is_media, splitter);
                        }));
                    return;
                }
                // Pool miss — connect directly
                do_ws_connect(session, req, ws_init, dc, is_media, target_ip, domains, dc_key, init_patched);
            }));
        return;
    }

    do_ws_connect(session, req, init, dc, is_media, target_ip, domains, dc_key, init_patched);
}

void ProxyLogic::do_ws_connect(std::shared_ptr<Socks5Session> session,
                               const Socks5Request& req,
                               const std::vector<uint8_t>& init,
                               int dc, bool is_media,
                               const std::string& target_ip,
                               const std::vector<std::string>& domains,
                               std::pair<int,bool> dc_key,
                               bool init_patched) {
    auto ws = std::make_shared<WebSocketClient>(io_context_);
    auto domain_index = std::make_shared<size_t>(0);
    auto all_redirects = std::make_shared<bool>(true);

    using TryFn = std::function<void()>;
    auto try_holder = std::make_shared<std::shared_ptr<TryFn>>(std::make_shared<TryFn>());
    **try_holder = [this, session, ws, init, dc, is_media, req, target_ip, domains,
                    domain_index, all_redirects, dc_key, init_patched, try_holder]() {
        if (*domain_index >= domains.size()) {
            Logger::warn("All WebSocket domains failed for DC%d%s", dc, is_media ? "m" : "");
            if (*all_redirects) blacklist_dc(dc, is_media);
            else set_dc_cooldown(dc, is_media, DC_FAIL_COOLDOWN);
            tcp_fallback(session, req, init);
            return;
        }
        std::string domain = domains[(*domain_index)++];
        ws->async_connect(target_ip, domain, "/apiws",
            boost::asio::bind_executor(strand_,
            [this, session, ws, init, dc, is_media, all_redirects, try_holder, init_patched]
            (const boost::system::error_code& ec) {
                if (ec) {
                    Logger::warn("WebSocket connect failed: %s", ec.message().c_str());
                    stats_.ws_errors++;
                    if (ec != boost::asio::error::connection_refused)
                        *all_redirects = false;
                    (**try_holder)();
                    return;
                }
                stats_.connections_ws++;
                Logger::info("WebSocket connected to DC%d%s", dc, is_media ? "m" : "");
                ws->async_send(init, boost::asio::bind_executor(strand_,
                    [this, session, ws, init, dc, is_media, init_patched]
                    (const boost::system::error_code& ec) {
                        if (ec) { Logger::error("Failed to send init DC%d: %s", dc, ec.message().c_str()); return; }
                        Logger::debug("Init sent to DC%d, starting bridge", dc);
                        std::shared_ptr<MsgSplitter> splitter;
                        if (init_patched) {
                            try { splitter = std::make_shared<MsgSplitter>(init); } catch (...) {}
                        }
                        bridge_ws(session, ws, init, dc, is_media, splitter);
                    }));
            }));
    };
    (**try_holder)();
}

void ProxyLogic::handle_passthrough(std::shared_ptr<Socks5Session> session,
                                   const Socks5Request& req) {
    auto remote_socket = std::make_shared<tcp::socket>(io_context_);
    tcp::resolver resolver(io_context_);
    try {
        auto endpoints = resolver.resolve(req.address, std::to_string(req.port));
        boost::asio::async_connect(*remote_socket, endpoints,
            boost::asio::bind_executor(strand_,
            [this, session, remote_socket](const boost::system::error_code& ec, const tcp::endpoint&) {
                if (ec) {
                    Logger::warn("Passthrough connect failed: %s", ec.message().c_str());
                    return;
                }
                bridge_tcp(session, std::move(*remote_socket), {});
            }));
    } catch (const std::exception& e) {
        Logger::error("Passthrough resolve failed: %s", e.what());
    }
}

void ProxyLogic::bridge_ws(std::shared_ptr<Socks5Session> session,
                           std::shared_ptr<WebSocketClient> ws,
                           const std::vector<uint8_t>& init_packet,
                           int dc, bool is_media,
                           std::shared_ptr<MsgSplitter> splitter) {
    auto closed = std::make_shared<std::atomic<bool>>(false);
    auto cleanup = [session, ws, closed](const boost::system::error_code&) {
        if (closed->exchange(true)) return;
        try { if (ws) ws->close(); } catch (...) {}
        try { boost::system::error_code ec; session->socket().close(ec); } catch (...) {}
    };

    // Use shared_ptr to a shared_ptr so the inner lambda can keep the outer alive
    using Fn = std::function<void()>;
    auto tcp_to_ws_holder = std::make_shared<std::shared_ptr<Fn>>(std::make_shared<Fn>());
    auto ws_to_tcp_holder = std::make_shared<std::shared_ptr<Fn>>(std::make_shared<Fn>());

    **tcp_to_ws_holder = [this, session, ws, cleanup, splitter, tcp_to_ws_holder]() {
        auto buffer = std::make_shared<std::vector<uint8_t>>(65536);
        session->socket().async_read_some(boost::asio::buffer(*buffer),
            [this, ws, buffer, cleanup, splitter, tcp_to_ws_holder]
            (const boost::system::error_code& ec, std::size_t bytes) {
                if (ec) { cleanup(ec); return; }
                stats_.bytes_up += bytes;
                std::vector<uint8_t> data(buffer->begin(), buffer->begin() + bytes);
                auto send_cb = [cleanup, tcp_to_ws_holder](const boost::system::error_code& ec) {
                    if (ec) { cleanup(ec); return; }
                    (**tcp_to_ws_holder)();
                };
                if (splitter) {
                    auto parts = splitter->split(data);
                    if (parts.size() > 1) ws->async_send_batch(parts, send_cb);
                    else ws->async_send(parts[0], send_cb);
                } else {
                    ws->async_send(data, send_cb);
                }
            });
    };

    **ws_to_tcp_holder = [this, session, ws, cleanup, ws_to_tcp_holder]() {
        ws->async_read(
            [this, session, cleanup, ws_to_tcp_holder]
            (const boost::system::error_code& ec, std::vector<uint8_t> data) {
                if (ec) { cleanup(ec); return; }
                stats_.bytes_down += data.size();
                auto dp = std::make_shared<std::vector<uint8_t>>(std::move(data));
                boost::asio::async_write(session->socket(), boost::asio::buffer(*dp),
                    [dp, cleanup, ws_to_tcp_holder](const boost::system::error_code& wec, std::size_t) {
                        if (wec) { cleanup(wec); return; }
                        (**ws_to_tcp_holder)();
                    });
            });
    };

    (**tcp_to_ws_holder)();
    (**ws_to_tcp_holder)();
}

void ProxyLogic::bridge_tcp(std::shared_ptr<Socks5Session> session,
                           tcp::socket remote_socket,
                           const std::vector<uint8_t>& init_packet) {
    auto remote = std::make_shared<tcp::socket>(std::move(remote_socket));

    auto closed = std::make_shared<std::atomic<bool>>(false);
    auto cleanup = [session, remote, closed]() {
        if (closed->exchange(true)) return;
        try { boost::system::error_code ec; remote->close(ec); } catch (...) {}
        try { boost::system::error_code ec; session->socket().close(ec); } catch (...) {}
    };

    using Fn = std::function<void()>;
    auto up_holder   = std::make_shared<std::shared_ptr<Fn>>(std::make_shared<Fn>());
    auto down_holder = std::make_shared<std::shared_ptr<Fn>>(std::make_shared<Fn>());

    **up_holder = [this, session, remote, cleanup, up_holder]() {
        auto buffer = std::make_shared<std::vector<uint8_t>>(65536);
        session->socket().async_read_some(boost::asio::buffer(*buffer),
            [this, remote, buffer, cleanup, up_holder]
            (const boost::system::error_code& ec, std::size_t bytes) {
                if (ec) { cleanup(); return; }
                stats_.bytes_up += bytes;
                boost::asio::async_write(*remote, boost::asio::buffer(*buffer, bytes),
                    [buffer, cleanup, up_holder](const boost::system::error_code& ec, std::size_t) {
                        if (ec) { cleanup(); return; }
                        (**up_holder)();
                    });
            });
    };

    **down_holder = [this, session, remote, cleanup, down_holder]() {
        auto buffer = std::make_shared<std::vector<uint8_t>>(65536);
        remote->async_read_some(boost::asio::buffer(*buffer),
            [this, session, buffer, cleanup, down_holder]
            (const boost::system::error_code& ec, std::size_t bytes) {
                if (ec) { cleanup(); return; }
                stats_.bytes_down += bytes;
                auto data = std::make_shared<std::vector<uint8_t>>(buffer->begin(), buffer->begin() + bytes);
                boost::asio::async_write(session->socket(), boost::asio::buffer(*data),
                    [data, cleanup, down_holder](const boost::system::error_code& ec, std::size_t) {
                        if (ec) { cleanup(); return; }
                        (**down_holder)();
                    });
            });
    };

    (**up_holder)();
    (**down_holder)();
}

} // namespace tgproxy
