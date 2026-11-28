#include <boost/asio/executor_work_guard.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>

#include "context.hpp"

namespace beast = boost::beast;

namespace network {

context::context(std::string_view host, std::string_view port,
                 std::shared_ptr<spdlog::logger> log)
  : log(std::move(log)), host(host), port(port),
    ssl(ssl::context::tlsv13_client), work_(net::make_work_guard(io)) {
  ssl.set_default_verify_paths();
  ssl.set_verify_mode(ssl::verify_peer);
}

void context::ssl_set_hostname(SSL* ssl) {
  if (!SSL_set_tlsext_host_name(ssl, host.data()))
    throw beast::system_error(static_cast<int>(::ERR_get_error()),
                              net::error::get_ssl_category());
}

} // namespace network
