#pragma once

#include <atomic>
#include <memory>

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/ssl.hpp>

#include <spdlog/logger.h>

#include "error.hpp"

namespace net = boost::asio;
namespace ssl = net::ssl;
using tcp = net::ip::tcp;

namespace network {

class context : public std::enable_shared_from_this<context> {
public:
  context(std::string_view host, std::string_view port,
          std::shared_ptr<spdlog::logger> log);

  void ssl_set_hostname(SSL*);

  std::atomic<err::code> err;
  std::shared_ptr<spdlog::logger> log;
  std::string_view host;
  std::string_view port;
  net::io_context io;
  ssl::context ssl;

private:
  net::executor_work_guard<net::io_context::executor_type> work_;
}; // class context

} // namespace network
