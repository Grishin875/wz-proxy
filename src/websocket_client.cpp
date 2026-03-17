#include "websocket_client.h"
#include "logger.h"
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <openssl/sha.h>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/buffer.h>
#include <random>
#include <sstream>
#include <iomanip>

namespace tgproxy {

using boost::asio::ip::tcp;

static std::string base64_encode(const std::vector<uint8_t>& data) {
    BIO* bio = BIO_new(BIO_s_mem());
    BIO* b64 = BIO_new(BIO_f_base64());
    BIO_set_flags(b64, BIO_FLAGS_BASE64_NO_NL);
    bio = BIO_push(b64, bio);
    BIO_write(bio, data.data(), data.size());
    BIO_flush(bio);
    
    BUF_MEM* buffer;
    BIO_get_mem_ptr(bio, &buffer);
    std::string result(buffer->data, buffer->length);
    BIO_free_all(bio);
    
    return result;
}

WebSocketClient::WebSocketClient(boost::asio::io_context& io_context)
    : io_context_(io_context)
    , ssl_context_(ssl::context::tls_client)
{
    // verify_none because we connect by IP with SNI domain - cert won't match IP
    ssl_context_.set_verify_mode(ssl::verify_none);
    ssl_context_.set_options(
        ssl::context::default_workarounds |
        ssl::context::no_sslv2 |
        ssl::context::no_sslv3);
}

void WebSocketClient::async_connect(const std::string& ip, const std::string& domain,
                                    const std::string& path, ConnectHandler handler) {
    tcp::resolver resolver(io_context_);
    
    try {
        auto endpoints = resolver.resolve(ip, "443");
        
        ssl_socket_ = std::make_unique<ssl::stream<tcp::socket>>(io_context_, ssl_context_);
        SSL_set_tlsext_host_name(ssl_socket_->native_handle(), domain.c_str());
        
        // Set socket timeout
        auto deadline = std::make_shared<boost::asio::steady_timer>(io_context_);
        deadline->expires_after(std::chrono::seconds(10));
        
        auto self = shared_from_this();
        boost::asio::async_connect(ssl_socket_->lowest_layer(), endpoints,
            [this, self, domain, path, handler, deadline](const boost::system::error_code& ec, const tcp::endpoint&) {
                deadline->cancel();
                
                if (ec) {
                    Logger::debug("TCP connect failed to %s: %s", domain.c_str(), ec.message().c_str());
                    handler(ec);
                    return;
                }
                Logger::debug("TCP connected to %s, starting SSL handshake", domain.c_str());
                
                boost::system::error_code opt_ec;
                ssl_socket_->lowest_layer().set_option(tcp::no_delay(true), opt_ec);
                
                ssl_socket_->async_handshake(ssl::stream_base::client,
                    [this, self, domain, path, handler](const boost::system::error_code& ec) {
                        if (ec) {
                            Logger::debug("SSL handshake failed for %s: %s", domain.c_str(), ec.message().c_str());
                            handler(ec);
                            return;
                        }
                        Logger::debug("SSL handshake done for %s, sending WS upgrade", domain.c_str());
                        do_handshake(domain, path, handler);
                    });
            });
        
        deadline->async_wait([this, self, domain](const boost::system::error_code& ec) {
            if (!ec && ssl_socket_) {
                Logger::debug("WS connect timeout for %s", domain.c_str());
                boost::system::error_code close_ec;
                ssl_socket_->lowest_layer().close(close_ec);
            }
        });
    } catch (const std::exception& e) {
        handler(boost::asio::error::host_not_found);
    }
}

void WebSocketClient::do_handshake(const std::string& domain, const std::string& path,
                                   ConnectHandler handler) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 255);
    
    std::vector<uint8_t> key_bytes(16);
    for (auto& b : key_bytes) b = dis(gen);
    std::string ws_key = base64_encode(key_bytes);
    
    std::ostringstream request;
    request << "GET " << path << " HTTP/1.1\r\n"
            << "Host: " << domain << "\r\n"
            << "Upgrade: websocket\r\n"
            << "Connection: Upgrade\r\n"
            << "Sec-WebSocket-Key: " << ws_key << "\r\n"
            << "Sec-WebSocket-Version: 13\r\n"
            << "Sec-WebSocket-Protocol: binary\r\n"
            << "Origin: https://web.telegram.org\r\n"
            << "User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            << "AppleWebKit/537.36 (KHTML, like Gecko) "
            << "Chrome/131.0.0.0 Safari/537.36\r\n"
            << "\r\n";
    
    // keep req_str alive until async_write completes
    auto req_buf = std::make_shared<std::string>(request.str());
    auto self = shared_from_this();
    boost::asio::async_write(*ssl_socket_, boost::asio::buffer(*req_buf),
        [this, self, req_buf, handler](const boost::system::error_code& ec, std::size_t) {
            if (ec) { handler(ec); return; }
            read_http_line(std::make_shared<int>(0), std::make_shared<std::string>(), false, handler);
        });
}

void WebSocketClient::read_http_line(std::shared_ptr<int> status_code,
                                     std::shared_ptr<std::string> location,
                                     bool got_status, ConnectHandler handler) {
    auto self = shared_from_this();
    // Read exactly one line like Python reader.readline()
    // read_buf_ accumulates only what we haven't consumed yet
    boost::asio::async_read_until(*ssl_socket_, read_buf_, "\r\n",
        [this, self, status_code, location, got_status, handler]
        (const boost::system::error_code& ec, std::size_t bytes) {
            if (ec) { handler(ec); return; }
            // extract exactly `bytes` from buf (the line including \r\n)
            std::string line(boost::asio::buffers_begin(read_buf_.data()),
                             boost::asio::buffers_begin(read_buf_.data()) + bytes);
            read_buf_.consume(bytes);
            // strip trailing \r\n
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
                line.pop_back();

            if (!got_status) {
                size_t p1 = line.find(' ');
                if (p1 != std::string::npos) {
                    size_t p2 = line.find(' ', p1 + 1);
                    try { *status_code = std::stoi(line.substr(p1 + 1, p2 - p1 - 1)); } catch (...) {}
                }
                read_http_line(status_code, location, true, handler);
            } else if (line.empty()) {
                // blank line = end of headers; read_buf_ has ONLY WS frame bytes now
                if (*status_code == 101) {
                    connected_ = true;
                    handler(boost::system::error_code());
                } else {
                    Logger::warn("WS handshake failed: code=%d location=%s",
                                 *status_code, location->c_str());
                    handler(boost::asio::error::connection_refused);
                }
            } else {
                std::string low = line;
                for (auto& c : low) c = (char)tolower((unsigned char)c);
                if (low.rfind("location:", 0) == 0) {
                    size_t colon = line.find(':');
                    *location = line.substr(colon + 1);
                    location->erase(0, location->find_first_not_of(" \t"));
                }
                read_http_line(status_code, location, true, handler);
            }
        });
}

void WebSocketClient::async_send(const std::vector<uint8_t>& data,
                                 std::function<void(const boost::system::error_code&)> handler) {
    if (!connected_) { handler(boost::asio::error::not_connected); return; }
    auto frame = std::make_shared<std::vector<uint8_t>>(build_frame(WsOpcode::Binary, data, true));
    boost::asio::async_write(*ssl_socket_, boost::asio::buffer(*frame),
        [frame, handler](const boost::system::error_code& ec, std::size_t) {
            handler(ec);
        });
}

void WebSocketClient::async_send_batch(const std::vector<std::vector<uint8_t>>& parts,
                                       std::function<void(const boost::system::error_code&)> handler) {
    if (!connected_) { handler(boost::asio::error::not_connected); return; }
    auto combined = std::make_shared<std::vector<uint8_t>>();
    for (const auto& part : parts) {
        auto frame = build_frame(WsOpcode::Binary, part, true);
        combined->insert(combined->end(), frame.begin(), frame.end());
    }
    boost::asio::async_write(*ssl_socket_, boost::asio::buffer(*combined),
        [combined, handler](const boost::system::error_code& ec, std::size_t) {
            handler(ec);
        });
}

// Read n bytes from streambuf (consuming them)
static std::vector<uint8_t> sbuf_read(boost::asio::streambuf& buf, std::size_t n) {
    std::vector<uint8_t> out(n);
    std::istream is(&buf);
    is.read(reinterpret_cast<char*>(out.data()), (std::streamsize)n);
    return out;
}

void WebSocketClient::read_payload(uint8_t opcode, bool is_masked,
                                   uint64_t len, ReadHandler handler) {
    auto self = shared_from_this();
    std::size_t extra = is_masked ? 4 + (std::size_t)len : (std::size_t)len;
    std::size_t have = read_buf_.size();
    if (have >= extra) {
        finish_payload(opcode, is_masked, len, handler);
        return;
    }
    boost::asio::async_read(*ssl_socket_, read_buf_,
        boost::asio::transfer_exactly(extra - have),
        [this, self, opcode, is_masked, len, handler]
        (boost::system::error_code ec, std::size_t) {
            if (ec) { handler(ec, {}); return; }
            finish_payload(opcode, is_masked, len, handler);
        });
}

void WebSocketClient::finish_payload(uint8_t opcode, bool is_masked,
                                     uint64_t len, ReadHandler handler) {
    std::vector<uint8_t> payload;
    if (is_masked) {
        std::vector<uint8_t> mask_key = sbuf_read(read_buf_, 4);
        std::vector<uint8_t> raw      = sbuf_read(read_buf_, (std::size_t)len);
        payload = xor_mask(raw, mask_key);
    } else {
        payload = sbuf_read(read_buf_, (std::size_t)len);
    }
    if (opcode == static_cast<uint8_t>(WsOpcode::Close)) {
        connected_ = false;
        handler(boost::asio::error::eof, {});
    } else if (opcode == static_cast<uint8_t>(WsOpcode::Binary) ||
               opcode == static_cast<uint8_t>(WsOpcode::Text)) {
        Logger::debug("WS recv frame: opcode=%d masked=%d payload=%zu", opcode, is_masked, payload.size());
        handler(boost::system::error_code(), payload);
    } else {
        Logger::debug("WS recv frame: opcode=%d (skip)", opcode);
        read_frame_from_buf(handler); // ping/pong — skip
    }
}

void WebSocketClient::read_frame_from_buf(ReadHandler handler) {
    auto self = shared_from_this();
    std::size_t have = read_buf_.size();
    if (have >= 2) {
        read_frame_header(handler);
        return;
    }
    boost::asio::async_read(*ssl_socket_, read_buf_,
        boost::asio::transfer_exactly(2 - have),
        [this, self, handler](boost::system::error_code ec, std::size_t) {
            if (ec) { handler(ec, {}); return; }
            read_frame_header(handler);
        });
}

void WebSocketClient::read_frame_header(ReadHandler handler) {
    auto self = shared_from_this();
    std::vector<uint8_t> hdr = sbuf_read(read_buf_, 2);
    uint8_t opcode  = hdr[0] & 0x0F;
    bool is_masked  = (hdr[1] & 0x80) != 0;
    uint64_t length = hdr[1] & 0x7F;

    if (length == 126) {
        std::size_t have = read_buf_.size();
        if (have >= 2) {
            std::vector<uint8_t> lb = sbuf_read(read_buf_, 2);
            uint16_t len = (uint16_t)((lb[0] << 8) | lb[1]);
            read_payload(opcode, is_masked, len, handler);
            return;
        }
        boost::asio::async_read(*ssl_socket_, read_buf_,
            boost::asio::transfer_exactly(2 - have),
            [this, self, opcode, is_masked, handler]
            (boost::system::error_code ec, std::size_t) {
                if (ec) { handler(ec, {}); return; }
                std::vector<uint8_t> lb = sbuf_read(read_buf_, 2);
                uint16_t len = (uint16_t)((lb[0] << 8) | lb[1]);
                read_payload(opcode, is_masked, len, handler);
            });
    } else if (length == 127) {
        std::size_t have = read_buf_.size();
        if (have >= 8) {
            std::vector<uint8_t> lb = sbuf_read(read_buf_, 8);
            uint64_t len = 0;
            for (int i = 0; i < 8; ++i) len = (len << 8) | lb[i];
            read_payload(opcode, is_masked, len, handler);
            return;
        }
        boost::asio::async_read(*ssl_socket_, read_buf_,
            boost::asio::transfer_exactly(8 - have),
            [this, self, opcode, is_masked, handler]
            (boost::system::error_code ec, std::size_t) {
                if (ec) { handler(ec, {}); return; }
                std::vector<uint8_t> lb = sbuf_read(read_buf_, 8);
                uint64_t len = 0;
                for (int i = 0; i < 8; ++i) len = (len << 8) | lb[i];
                read_payload(opcode, is_masked, len, handler);
            });
    } else {
        read_payload(opcode, is_masked, length, handler);
    }
}

void WebSocketClient::async_read(ReadHandler handler) {
    if (!connected_) { handler(boost::asio::error::not_connected, {}); return; }
    read_frame_from_buf(handler);
}

void WebSocketClient::close() {
    if (!connected_) return;
    connected_ = false;
    
    if (!ssl_socket_) return;
    
    // Only close the TCP socket - safe to call from any context.
    // Do NOT call ssl_socket_->shutdown() or async_write here:
    // there may be pending async ops on the same socket which would cause UB.
    try {
        boost::system::error_code ec;
        ssl_socket_->lowest_layer().close(ec);
    } catch (...) {}
}

std::vector<uint8_t> WebSocketClient::build_frame(WsOpcode opcode, 
                                                  const std::vector<uint8_t>& data, 
                                                  bool mask) {
    std::vector<uint8_t> frame;
    frame.push_back(0x80 | static_cast<uint8_t>(opcode)); // FIN + opcode
    
    uint64_t length = data.size();
    uint8_t mask_bit = mask ? 0x80 : 0x00;
    
    if (length < 126) {
        frame.push_back(mask_bit | static_cast<uint8_t>(length));
    } else if (length < 65536) {
        frame.push_back(mask_bit | 126);
        frame.push_back((length >> 8) & 0xFF);
        frame.push_back(length & 0xFF);
    } else {
        frame.push_back(mask_bit | 127);
        for (int i = 7; i >= 0; --i) {
            frame.push_back((length >> (i * 8)) & 0xFF);
        }
    }
    
    if (mask) {
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> dis(0, 255);
        
        std::vector<uint8_t> mask_key(4);
        for (auto& b : mask_key) b = dis(gen);
        
        frame.insert(frame.end(), mask_key.begin(), mask_key.end());
        
        auto masked = xor_mask(data, mask_key);
        frame.insert(frame.end(), masked.begin(), masked.end());
    } else {
        frame.insert(frame.end(), data.begin(), data.end());
    }
    
    return frame;
}

std::vector<uint8_t> WebSocketClient::xor_mask(const std::vector<uint8_t>& data,
                                               const std::vector<uint8_t>& mask) {
    std::vector<uint8_t> result(data.size());
    for (size_t i = 0; i < data.size(); ++i) {
        result[i] = data[i] ^ mask[i % mask.size()];
    }
    return result;
}

} // namespace tgproxy
