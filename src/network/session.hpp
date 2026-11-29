#pragma once

#include <array>
#include <boost/system/detail/error_code.hpp>
#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>

#include <error.hpp>

#include "context.hpp"

namespace beast = boost::beast;
namespace http = beast::http;
namespace sys = boost::system;

namespace network::sync {

class session {
public:
  session(std::shared_ptr<context>);

  template <typename Req>
  void operator<<(Req&&);
  void operator>>(std::string&);

private:
  std::shared_ptr<context> ctx_;
  beast::ssl_stream<beast::tcp_stream> stream_;
  beast::flat_buffer buffer_;
}; // class session

template <typename Req>
void session::operator<<(Req&& r) {
  http::request<http::string_body> req;
  r.compile(req);
  http::write(stream_, req);
}

} // namespace network::sync

namespace network::async {

template <typename Derived>
class session_base
  : public std::enable_shared_from_this<session_base<Derived>> {
public:
  template <typename Cb>
  session_base(std::shared_ptr<context>, Cb&& hook);
  virtual ~session_base() = default;

  void start();

protected:
  std::shared_ptr<context> ctx_;
  std::function<void(std::string_view)> hook_;
  http::request<http::string_body> request_;
  tcp::resolver resolver_;
  beast::flat_buffer buffer_;
  beast::ssl_stream<beast::tcp_stream> stream_;

  // Timeout watchdog
  net::steady_timer wd_;
  std::size_t tries_, delay_;

protected:
  std::shared_ptr<Derived> self();
  void fail(beast::error_code ec, char const* what, err::code);
  void shutdown();
  void start_timer(std::size_t s);
  void reset_watchdog();

private:
  static constexpr std::size_t max_tries = 3;

private:
  void on_resolve(beast::error_code, tcp::resolver::results_type);
  void on_connect(beast::error_code,
                  tcp::resolver::results_type::endpoint_type);
  void on_handshake(beast::error_code);
  void on_shutdown(beast::error_code);

  void on_expire(sys::error_code);
}; // class session_base

class session final : public session_base<session> {
public:
  template <typename Cb>
  session(std::shared_ptr<context>, Cb&& hook);

  template <typename Req>
  void operator<<(Req&&);

private:
  friend class session_base<session>;

  http::response<http::string_body> response_;

  void on_write(beast::error_code, std::size_t);
  void on_read(beast::error_code, std::size_t);
}; // class session

class stream_session final : public session_base<stream_session> {
public:
  template <typename Cb>
  stream_session(std::shared_ptr<context>, Cb&& hook);

  template <typename Req>
  void operator<<(Req&&);

private:
  friend class session_base<stream_session>;

  std::array<char, 8192> chunk_buffer_;
  http::response_parser<http::buffer_body> parser_;
  std::string accum_;

  void on_write(beast::error_code, std::size_t);
  void on_read_header(beast::error_code, std::size_t);
  void on_read_body(beast::error_code, std::size_t);

  void prepare_buffer();
  void process_chunk();
  void read_body();
}; // class stream_session

template <typename Derived>
template <typename Cb>
session_base<Derived>::session_base(std::shared_ptr<context> ctx, Cb&& hook)
  : ctx_(std::move(ctx)), hook_(std::forward<Cb>(hook)), resolver_(ctx_->io),
    stream_(ctx_->io, ctx_->ssl), wd_(ctx_->io), tries_(max_tries), delay_(5) {
  ctx_->ssl_set_hostname(stream_.native_handle());
}

template <typename Derived>
std::shared_ptr<Derived> session_base<Derived>::self() {
  return std::static_pointer_cast<Derived>(this->shared_from_this());
}
template <typename Derived>
void session_base<Derived>::fail(beast::error_code ec, char const* what,
                                 err::code err) {
  reset_watchdog();
  ctx_->log->error("{}", err::message(err));
  ctx_->log->error(std::format("[internal] {}: {}", what, ec.message()));
  shutdown();
}

template <typename Derived>
void session_base<Derived>::shutdown() {
  stream_.async_shutdown(
    beast::bind_front_handler(&session_base::on_shutdown, self()));
}

template <typename Derived>
void session_base<Derived>::start_timer(std::size_t s) {
  wd_.expires_after(std::chrono::seconds(s));
  wd_.async_wait([self = self()](sys::error_code ec) { self->on_expire(ec); });
}

template <typename Derived>
void session_base<Derived>::reset_watchdog() {
  wd_.cancel();
  tries_ = max_tries;
  delay_ = 5;
}

template <typename Derived>
void session_base<Derived>::start() {
  start_timer(5);
  resolver_.async_resolve(
    ctx_->host, ctx_->port,
    beast::bind_front_handler(&session_base::on_resolve, self()));
}

template <typename Derived>
void session_base<Derived>::on_resolve(beast::error_code ec,
                                       tcp::resolver::results_type results) {
  wd_.cancel();

  if (ec)
    return fail(ec, "resolve", err::code::session_resolve);

  using namespace std::literals;
  start_timer(5);
  beast::get_lowest_layer(stream_).async_connect(
    results, beast::bind_front_handler(&session_base::on_connect, self()));
}

template <typename Derived>
void session_base<Derived>::on_connect(
  beast::error_code ec, tcp::resolver::results_type::endpoint_type) {
  wd_.cancel();

  if (ec)
    return fail(ec, "connect", err::code::session_connect);

  start_timer(5);
  stream_.async_handshake(
    ssl::stream_base::client,
    beast::bind_front_handler(&session_base::on_handshake, self()));
}

template <typename Derived>
void session_base<Derived>::on_handshake(beast::error_code ec) {
  wd_.cancel();

  if (ec)
    return fail(ec, "handshake", err::code::session_handshake);

  using namespace std::literals;
  start_timer(5);
  http::async_write(stream_, request_,
                    beast::bind_front_handler(&Derived::on_write, self()));
}

template <typename Derived>
void session_base<Derived>::on_shutdown(beast::error_code ec) {
  // Non-compliant servers don't participate in the SSL/TLS shutdown process and
  // close the underlying transport layer. This causes the shutdown operation to
  // complete with a `stream_truncated` error. One might decide not to log such
  // errors as there are many non-compliant servers in the wild.
  if (ec && ec != net::ssl::error::stream_truncated)
    ctx_->log->info("session shutdown: {}", ec.what());
  else
    ctx_->log->info("session closed");
}

template <typename Derived>
void session_base<Derived>::on_expire(sys::error_code ec) {
  if (ec == net::error::operation_aborted)
    return;

  if (tries_ == 0) {
    ctx_->err.store(err::code::connection_time_out);
    return fail(ec, "connection timed out", err::code::connection_time_out);
  }

  ctx_->log->warn("reconnecting after {} seconds, try {}", delay_,
                  max_tries - tries_ + 1);
  std::this_thread::sleep_for(std::chrono::seconds(delay_));
  delay_ += 5;
  --tries_;

  start();
}

template <typename Cb>
session::session(std::shared_ptr<context> ctx, Cb&& hook)
  : session_base(std::move(ctx), std::forward<Cb>(hook)) {}

template <typename Req>
void session::operator<<(Req&& r) {
  r.compile(request_);
  start();
  ctx_->log->debug("session started");
}

template <typename Cb>
stream_session::stream_session(std::shared_ptr<context> ctx, Cb&& hook)
  : session_base(std::move(ctx), std::forward<Cb>(hook)) {
  accum_.reserve(chunk_buffer_.size());
}

template <typename Req>
void stream_session::operator<<(Req&& r) {
  r.compile(request_);
  start();
  ctx_->log->debug("stream session started");
}

} // namespace network::async
