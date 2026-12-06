#pragma once

#include <chrono>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace profiler
{

class HttpError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

struct CaseInsensitiveLess
{
    bool operator()(const std::string& a, const std::string& b) const noexcept;
};

struct HttpResponse
{
    int status = 0;
    std::map<std::string, std::string, CaseInsensitiveLess> headers;
    std::string body;
};

// Przyrostowy parser odpowiedzi HTTP/1.1: obsługuje Content-Length, Transfer-Encoding: chunked
// oraz odpowiedzi bez treści (1xx, 204, 304). Dane można podawać w dowolnych kawałkach.
class HttpResponseParser
{
public:
    // Zwraca true, gdy odpowiedź jest kompletna. Rzuca HttpError przy błędnym formacie.
    bool feed(std::string_view data);

    // Dla odpowiedzi bez długości (treść do końca połączenia): zgłasza koniec strumienia.
    // Zwraca true, jeśli odpowiedź udało się zakończyć.
    bool finish_on_eof();

    bool done() const noexcept { return state_ == State::Done; }
    const HttpResponse& response() const noexcept { return response_; }

private:
    enum class State
    {
        Headers,
        Body,
        ChunkSize,
        ChunkData,
        ChunkDataEnd,
        Trailers,
        UntilClose,
        Done
    };

    void parse_head(std::string_view head);

    State state_ = State::Headers;
    HttpResponse response_;
    std::string buffer_;
    std::size_t remaining_ = 0;
};

// Klient HTTP/1.1 po gnieździe domenowym UNIX (np. /var/run/docker.sock) z utrzymywanym
// połączeniem (keep-alive). Przy zerwaniu nieaktywnego połączenia ponawia żądanie raz na
// nowym połączeniu. Nie jest bezpieczny wątkowo.
class UnixHttpClient
{
public:
    explicit UnixHttpClient(std::string socket_path,
                            std::chrono::milliseconds timeout = std::chrono::milliseconds{5000});
    ~UnixHttpClient();

    UnixHttpClient(const UnixHttpClient&) = delete;
    UnixHttpClient& operator=(const UnixHttpClient&) = delete;

    HttpResponse get(std::string_view target);
    HttpResponse post(std::string_view target, std::string_view json_body);

private:
    HttpResponse request(std::string_view method, std::string_view target, std::string_view body);
    HttpResponse exchange(const std::string& message);
    void connect_socket();
    void close_socket() noexcept;

    std::string socket_path_;
    std::chrono::milliseconds timeout_;
    int fd_ = -1;
};

} // namespace profiler
