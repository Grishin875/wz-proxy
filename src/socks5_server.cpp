#include "socks5_server.h"
#include "logger.h"
#include <boost/asio.hpp>

namespace tgproxy {

using boost::asio::ip::tcp;

Socks5Session::Socks5Session(tcp::socket socket, ConnectCallback callback)
    : socket_(std::move(socket))
    , buffer_(4096)
    , connect_callback_(std::move(callback))
{
}

void Socks5Session::start() {
    Logger::debug("New SOCKS5 session started");
    handle_greeting();
}

void Socks5Session::handle_greeting() {
    auto self = shared_from_this();
    // Read exactly 2 bytes: version + nmethods
    boost::asio::async_read(socket_, boost::asio::buffer(buffer_, 2),
        [this, self](const boost::system::error_code& ec, std::size_t) {
            if (ec) { Logger::debug("Greeting read error: %s", ec.message().c_str()); return; }
            if (buffer_[0] != 0x05) { Logger::debug("Invalid SOCKS5 version"); return; }
            uint8_t nmethods = buffer_[1];
            // Read and discard nmethods bytes
            boost::asio::async_read(socket_, boost::asio::buffer(buffer_, nmethods),
                [this, self](const boost::system::error_code& ec, std::size_t) {
                    if (ec) { Logger::debug("Greeting methods read error: %s", ec.message().c_str()); return; }
                    auto response = std::make_shared<std::vector<uint8_t>>(std::vector<uint8_t>{0x05, 0x00});
                    boost::asio::async_write(socket_, boost::asio::buffer(*response),
                        [this, self, response](const boost::system::error_code& ec, std::size_t) {
                            if (!ec) handle_request();
                        });
                });
        });
}

void Socks5Session::handle_request() {
    auto self = shared_from_this();
    // Read exactly 4 bytes: ver, cmd, rsv, atyp
    boost::asio::async_read(socket_, boost::asio::buffer(buffer_, 4),
        [this, self](const boost::system::error_code& ec, std::size_t) {
            if (ec) { Logger::debug("Request read error: %s", ec.message().c_str()); return; }
            uint8_t ver = buffer_[0], cmd = buffer_[1], atyp = buffer_[3];
            if (ver != 0x05 || cmd != 0x01) { send_reply(0x07); return; }

            auto req = std::make_shared<Socks5Request>();
            req->atyp = atyp;

            if (atyp == 0x01) { // IPv4: read 4 bytes
                boost::asio::async_read(socket_, boost::asio::buffer(buffer_, 4),
                    [this, self, req](const boost::system::error_code& ec, std::size_t) {
                        if (ec) return;
                        char ip[16];
                        snprintf(ip, sizeof(ip), "%d.%d.%d.%d",
                            buffer_[0], buffer_[1], buffer_[2], buffer_[3]);
                        req->address = ip;
                        read_port(self, req);
                    });
            } else if (atyp == 0x03) { // Domain: read 1 byte length
                boost::asio::async_read(socket_, boost::asio::buffer(buffer_, 1),
                    [this, self, req](const boost::system::error_code& ec, std::size_t) {
                        if (ec) return;
                        uint8_t len = buffer_[0];
                        boost::asio::async_read(socket_, boost::asio::buffer(buffer_, len),
                            [this, self, req, len](const boost::system::error_code& ec, std::size_t) {
                                if (ec) return;
                                req->address = std::string(buffer_.begin(), buffer_.begin() + len);
                                read_port(self, req);
                            });
                    });
            } else if (atyp == 0x04) {
                send_reply(0x08);
            } else {
                send_reply(0x08);
            }
        });
}

void Socks5Session::read_port(std::shared_ptr<Socks5Session> self,
                               std::shared_ptr<Socks5Request> req) {
    boost::asio::async_read(socket_, boost::asio::buffer(buffer_, 2),
        [this, self, req](const boost::system::error_code& ec, std::size_t) {
            if (ec) return;
            req->port = (buffer_[0] << 8) | buffer_[1];
            Logger::debug("SOCKS5 request: %s:%d", req->address.c_str(), req->port);
            auto reply = std::make_shared<std::vector<uint8_t>>(
                std::vector<uint8_t>{0x05, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0});
            boost::asio::async_write(socket_, boost::asio::buffer(*reply),
                [this, self, req, reply](const boost::system::error_code& ec, std::size_t) {
                    if (!ec && connect_callback_) connect_callback_(self, *req);
                });
        });
}

void Socks5Session::send_reply(uint8_t status) {
    std::vector<uint8_t> reply = {0x05, status, 0x00, 0x01, 0, 0, 0, 0, 0, 0};
    boost::asio::async_write(socket_, boost::asio::buffer(reply),
        [](const boost::system::error_code&, std::size_t) {});
}

Socks5Server::Socks5Server(boost::asio::io_context& io_context,
                           const std::string& host, uint16_t port,
                           ConnectCallback callback)
    : io_context_(io_context)
    , acceptor_(io_context, tcp::endpoint(boost::asio::ip::make_address(host), port))
    , connect_callback_(std::move(callback))
{
}

void Socks5Server::start() {
    // Set socket options
    acceptor_.set_option(boost::asio::ip::tcp::acceptor::reuse_address(true));
    
    Logger::info("SOCKS5 server listening on %s:%d",
        acceptor_.local_endpoint().address().to_string().c_str(),
        acceptor_.local_endpoint().port());
    do_accept();
}

void Socks5Server::do_accept() {
    acceptor_.async_accept([this](const boost::system::error_code& ec, tcp::socket socket) {
        if (ec) {
            Logger::error("Accept error: %s", ec.message().c_str());
            // Don't continue accepting if there's a critical error
            if (ec == boost::asio::error::operation_aborted) {
                return;
            }
        } else {
            Logger::debug("Accepted new connection from %s",
                socket.remote_endpoint().address().to_string().c_str());
            
            // Set TCP_NODELAY
            boost::system::error_code opt_ec;
            socket.set_option(tcp::no_delay(true), opt_ec);
            
            auto session = std::make_shared<Socks5Session>(std::move(socket), connect_callback_);
            session->start();
        }
        do_accept();
    });
}

} // namespace tgproxy
