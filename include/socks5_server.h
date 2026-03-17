#pragma once

#include <boost/asio.hpp>
#include <memory>
#include <functional>

namespace tgproxy {

using boost::asio::ip::tcp;

struct Socks5Request {
    uint8_t atyp;
    std::string address;
    uint16_t port;
};

class Socks5Session : public std::enable_shared_from_this<Socks5Session> {
public:
    using ConnectCallback = std::function<void(std::shared_ptr<Socks5Session>, const Socks5Request&)>;
    
    Socks5Session(tcp::socket socket, ConnectCallback callback);
    void start();
    
    tcp::socket& socket() { return socket_; }
    std::vector<uint8_t>& buffer() { return buffer_; }

private:
    void handle_greeting();
    void handle_request();
    void read_port(std::shared_ptr<Socks5Session> self, std::shared_ptr<Socks5Request> req);
    void send_reply(uint8_t status);
    
    tcp::socket socket_;
    std::vector<uint8_t> buffer_;
    ConnectCallback connect_callback_;
};

class Socks5Server {
public:
    using ConnectCallback = Socks5Session::ConnectCallback;
    
    Socks5Server(boost::asio::io_context& io_context, 
                 const std::string& host, uint16_t port,
                 ConnectCallback callback);
    
    void start();

private:
    void do_accept();
    
    boost::asio::io_context& io_context_;
    tcp::acceptor acceptor_;
    ConnectCallback connect_callback_;
};

} // namespace tgproxy
