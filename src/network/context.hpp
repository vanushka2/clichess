#pragma once

#include <memory>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/ssl.hpp>

#include <spdlog/logger.h>

namespace net = boost::asio;
namespace ssl = net::ssl;
using tcp = net::ip::tcp;

namespace network {

class context : public std::enable_shared_from_this<context> {
public:
  context(std::string_view host, std::string_view port,
          std::shared_ptr<spdlog::logger> log);

  net::io_context& io() noexcept;
  ssl::context& ssl() noexcept;
  std::string_view host() const noexcept;
  std::string_view port() const noexcept;

  std::shared_ptr<spdlog::logger> log() noexcept;
  void run();
  void stop();
  void ssl_set_hostname(SSL*);

private:
  std::shared_ptr<spdlog::logger> log_;

  std::string_view host_;
  std::string_view port_;

  net::io_context ioc_;
  ssl::context tls_;

  net::executor_work_guard<net::io_context::executor_type> work_;
}; // class context

} // namespace network
