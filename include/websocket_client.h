#pragma once

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace tgproxy {

using boost::asio::ip::tcp;
namespace ssl = boost::asio::ssl;

enum class WsOpcode : uint8_t {
    Continuation = 0x0,
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA
};

class WsHandshakeError : public std::runtime_error {
public:
    WsHandshakeError(int status_code, const std::string& status_line, 
                     const std::string& location = "")
        : std::runtime_error("HTTP " + std::to_string(status_code) + ": " + status_line)
        , status_code_(status_code)
        , status_line_(status_line)
        , location_(location)
    {}
    
    int status_code() const { return status_code_; }
    const std::string& status_line() const { return status_line_; }
    const std::string& location() const { return location_; }
    bool is_redirect() const { 
        return status_code_ == 301 || status_code_ == 302 || 
               status_code_ == 303 || status_code_ == 307 || status_code_ == 308;
    }

private:
    int status_code_;
    std::string status_line_;
    std::string location_;
};

class WebSocketClient : public std::enable_shared_from_this<WebSocketClient> {
public:
    WebSocketClient(boost::asio::io_context& io_context);
    ~WebSocketClient() { close(); }
    
    using ConnectHandler = std::function<void(const boost::system::error_code&)>;
    using ReadHandler = std::function<void(const boost::system::error_code&, std::vector<uint8_t>)>;
    
    void async_connect(const std::string& ip, const std::string& domain, 
                      const std::string& path, ConnectHandler handler);
    
    void async_send(const std::vector<uint8_t>& data, 
                   std::function<void(const boost::system::error_code&)> handler);

    void async_send_batch(const std::vector<std::vector<uint8_t>>& parts,
                          std::function<void(const boost::system::error_code&)> handler);
    
    void async_read(ReadHandler handler);
    
    void close();
    
    bool is_open() const { return connected_; }

private:
    void do_handshake(const std::string& domain, const std::string& path, ConnectHandler handler);
    void read_http_line(std::shared_ptr<int> status_code, std::shared_ptr<std::string> location,
                        bool got_status, ConnectHandler handler);
    void read_frame_from_buf(ReadHandler handler);
    void read_frame_header(ReadHandler handler);
    void read_payload(uint8_t opcode, bool is_masked, uint64_t len, ReadHandler handler);
    void finish_payload(uint8_t opcode, bool is_masked, uint64_t len, ReadHandler handler);
    std::vector<uint8_t> build_frame(WsOpcode opcode, const std::vector<uint8_t>& data, bool mask);
    std::vector<uint8_t> xor_mask(const std::vector<uint8_t>& data, const std::vector<uint8_t>& mask);
    
    boost::asio::io_context& io_context_;
    ssl::context ssl_context_;
    std::unique_ptr<ssl::stream<tcp::socket>> ssl_socket_;
    boost::asio::streambuf read_buf_;
    bool connected_ = false;
};

} // namespace tgproxy
