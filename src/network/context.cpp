#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>

#include "context.hpp"

namespace beast = boost::beast;

namespace network {

context::context(std::string_view host, std::string_view port,
                 std::shared_ptr<spdlog::logger> log)
  : log_(std::move(log)), host_(host), port_(port),
    tls_(ssl::context::tlsv13_client), work_(net::make_work_guard(ioc_)) {
  tls_.set_default_verify_paths();
  tls_.set_verify_mode(ssl::verify_peer);
}

net::io_context& context::io() noexcept { return ioc_; }

ssl::context& context::ssl() noexcept { return tls_; }

std::string_view context::host() const noexcept { return host_; }

std::string_view context::port() const noexcept { return port_; }

std::shared_ptr<spdlog::logger> context::log() noexcept { return log_; }

void context::run() { ioc_.run(); }

void context::stop() { ioc_.stop(); }

void context::ssl_set_hostname(SSL* ssl) {
  if (!SSL_set_tlsext_host_name(ssl, host_.data()))
    throw beast::system_error(static_cast<int>(::ERR_get_error()),
                              net::error::get_ssl_category());
}

} // namespace network
