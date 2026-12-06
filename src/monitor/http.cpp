#include "monitor/http.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstring>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace profiler
{

namespace
{

char lower(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string_view trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
    {
        text.remove_suffix(1);
    }
    return text;
}

bool has_no_body(int status) noexcept
{
    return status / 100 == 1 || status == 204 || status == 304;
}

} // namespace

bool CaseInsensitiveLess::operator()(const std::string& a, const std::string& b) const noexcept
{
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [](char x, char y) { return lower(x) < lower(y); });
}

void HttpResponseParser::parse_head(std::string_view head)
{
    const auto line_end = head.find("\r\n");
    const std::string_view status_line = head.substr(0, line_end);

    // "HTTP/1.1 200 OK"
    const auto first_space = status_line.find(' ');
    if (!status_line.starts_with("HTTP/") || first_space == std::string_view::npos)
    {
        throw HttpError("Niepoprawna linia statusu HTTP");
    }
    const std::string_view code = status_line.substr(first_space + 1, 3);
    const auto [ptr, ec] =
        std::from_chars(code.data(), code.data() + code.size(), response_.status);
    if (ec != std::errc{} || ptr != code.data() + code.size())
    {
        throw HttpError("Niepoprawny kod statusu HTTP");
    }

    std::size_t position = line_end == std::string_view::npos ? head.size() : line_end + 2;
    while (position < head.size())
    {
        auto end = head.find("\r\n", position);
        if (end == std::string_view::npos)
        {
            end = head.size();
        }
        const std::string_view line = head.substr(position, end - position);
        position = end + 2;

        const auto colon = line.find(':');
        if (colon == std::string_view::npos)
        {
            throw HttpError("Niepoprawny nagłówek HTTP");
        }
        response_.headers[std::string(trim(line.substr(0, colon)))] =
            std::string(trim(line.substr(colon + 1)));
    }

    if (has_no_body(response_.status))
    {
        state_ = State::Done;
    }
    else if (const auto it = response_.headers.find("Transfer-Encoding");
             it != response_.headers.end() && it->second.find("chunked") != std::string::npos)
    {
        state_ = State::ChunkSize;
    }
    else if (const auto length = response_.headers.find("Content-Length");
             length != response_.headers.end())
    {
        std::size_t value = 0;
        const std::string& text = length->second;
        const auto [p, e] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (e != std::errc{} || p != text.data() + text.size())
        {
            throw HttpError("Niepoprawny Content-Length");
        }
        remaining_ = value;
        state_ = value == 0 ? State::Done : State::Body;
    }
    else
    {
        state_ = State::UntilClose;
    }
}

bool HttpResponseParser::feed(std::string_view data)
{
    buffer_.append(data);

    while (state_ != State::Done)
    {
        switch (state_)
        {
        case State::Headers:
        {
            const auto end = buffer_.find("\r\n\r\n");
            if (end == std::string::npos)
            {
                return false;
            }
            const std::string head = buffer_.substr(0, end);
            buffer_.erase(0, end + 4);
            parse_head(head);
            break;
        }
        case State::Body:
        {
            const std::size_t take = std::min(remaining_, buffer_.size());
            response_.body.append(buffer_, 0, take);
            buffer_.erase(0, take);
            remaining_ -= take;
            if (remaining_ > 0)
            {
                return false;
            }
            state_ = State::Done;
            break;
        }
        case State::ChunkSize:
        {
            const auto end = buffer_.find("\r\n");
            if (end == std::string::npos)
            {
                return false;
            }
            // Rozszerzenia chunku (po ';') są pomijane.
            const std::string_view line = std::string_view(buffer_).substr(0, end);
            const std::string_view hex = trim(line.substr(0, line.find(';')));
            std::size_t size = 0;
            const auto [p, e] = std::from_chars(hex.data(), hex.data() + hex.size(), size, 16);
            if (hex.empty() || e != std::errc{} || p != hex.data() + hex.size())
            {
                throw HttpError("Niepoprawny rozmiar chunku");
            }
            buffer_.erase(0, end + 2);
            remaining_ = size;
            state_ = size == 0 ? State::Trailers : State::ChunkData;
            break;
        }
        case State::ChunkData:
        {
            const std::size_t take = std::min(remaining_, buffer_.size());
            response_.body.append(buffer_, 0, take);
            buffer_.erase(0, take);
            remaining_ -= take;
            if (remaining_ > 0)
            {
                return false;
            }
            state_ = State::ChunkDataEnd;
            break;
        }
        case State::ChunkDataEnd:
        {
            if (buffer_.size() < 2)
            {
                return false;
            }
            if (buffer_.compare(0, 2, "\r\n") != 0)
            {
                throw HttpError("Brak CRLF po danych chunku");
            }
            buffer_.erase(0, 2);
            state_ = State::ChunkSize;
            break;
        }
        case State::Trailers:
        {
            // Pusta linia kończy odpowiedź; ewentualne nagłówki końcowe są ignorowane.
            const auto end = buffer_.find("\r\n");
            if (end == std::string::npos)
            {
                return false;
            }
            const bool empty_line = end == 0;
            buffer_.erase(0, end + 2);
            if (empty_line)
            {
                state_ = State::Done;
            }
            break;
        }
        case State::UntilClose:
            response_.body.append(buffer_);
            buffer_.clear();
            return false;
        case State::Done:
            break;
        }
    }
    return true;
}

bool HttpResponseParser::finish_on_eof()
{
    if (state_ == State::UntilClose)
    {
        state_ = State::Done;
    }
    return state_ == State::Done;
}

UnixHttpClient::UnixHttpClient(std::string socket_path, std::chrono::milliseconds timeout)
    : socket_path_(std::move(socket_path)), timeout_(timeout)
{
}

UnixHttpClient::~UnixHttpClient()
{
    close_socket();
}

void UnixHttpClient::close_socket() noexcept
{
    if (fd_ >= 0)
    {
        ::close(fd_);
        fd_ = -1;
    }
}

void UnixHttpClient::connect_socket()
{
    close_socket();

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (socket_path_.size() >= sizeof(address.sun_path))
    {
        throw HttpError("Ścieżka gniazda jest za długa: " + socket_path_);
    }
    std::memcpy(address.sun_path, socket_path_.c_str(), socket_path_.size() + 1);

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
    {
        throw HttpError(std::string("socket(): ") + std::strerror(errno));
    }

    const timeval tv{static_cast<time_t>(timeout_.count() / 1000),
                     static_cast<suseconds_t>((timeout_.count() % 1000) * 1000)};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0)
    {
        const int error = errno;
        ::close(fd);
        throw HttpError("Nie można połączyć z " + socket_path_ + ": " + std::strerror(error));
    }
    fd_ = fd;
}

HttpResponse UnixHttpClient::exchange(const std::string& message)
{
    std::size_t sent = 0;
    while (sent < message.size())
    {
        const ssize_t n = ::send(fd_, message.data() + sent, message.size() - sent, MSG_NOSIGNAL);
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            throw HttpError(std::string("send(): ") + std::strerror(errno));
        }
        sent += static_cast<std::size_t>(n);
    }

    HttpResponseParser parser;
    char buffer[8192];
    while (!parser.done())
    {
        const ssize_t n = ::recv(fd_, buffer, sizeof buffer, 0);
        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            throw HttpError(std::string("recv(): ") + std::strerror(errno));
        }
        if (n == 0)
        {
            if (!parser.finish_on_eof())
            {
                throw HttpError("Połączenie zamknięte przed końcem odpowiedzi");
            }
            break;
        }
        parser.feed(std::string_view(buffer, static_cast<std::size_t>(n)));
    }

    HttpResponse response = parser.response();
    const auto connection = response.headers.find("Connection");
    if (connection != response.headers.end() &&
        connection->second.find("close") != std::string::npos)
    {
        close_socket();
    }
    return response;
}

HttpResponse UnixHttpClient::request(std::string_view method, std::string_view target,
                                     std::string_view body)
{
    std::string message;
    message.reserve(160 + body.size());
    message.append(method).append(" ").append(target).append(" HTTP/1.1\r\nHost: docker\r\n");
    message.append("Accept: application/json\r\nConnection: keep-alive\r\n");
    if (!body.empty() || method == "POST")
    {
        message.append("Content-Type: application/json\r\nContent-Length: ")
            .append(std::to_string(body.size()))
            .append("\r\n");
    }
    message.append("\r\n").append(body);

    const bool reused = fd_ >= 0;
    if (!reused)
    {
        connect_socket();
    }
    try
    {
        return exchange(message);
    }
    catch (const HttpError&)
    {
        close_socket();
        if (!reused)
        {
            throw;
        }
    }

    // Połączenie utrzymywane mogło zostać zamknięte przez serwer; jedna ponowna próba.
    connect_socket();
    try
    {
        return exchange(message);
    }
    catch (const HttpError&)
    {
        close_socket();
        throw;
    }
}

HttpResponse UnixHttpClient::get(std::string_view target)
{
    return request("GET", target, {});
}

HttpResponse UnixHttpClient::post(std::string_view target, std::string_view json_body)
{
    return request("POST", target, json_body);
}

} // namespace profiler
