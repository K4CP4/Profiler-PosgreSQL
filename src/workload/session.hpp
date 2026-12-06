#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <pqxx/pqxx>

#include "util/clock.hpp"

namespace profiler
{

enum class Outcome : std::uint8_t
{
    Ok,
    SerializationFailure,
    Deadlock,
    Timeout,
    ConnectionLost,
    OtherError
};

std::string_view to_string(Outcome outcome) noexcept;

// Klasyfikuje wyjątek zgłoszony przez libpqxx na kategorię błędu zapisywaną w wynikach.
Outcome classify_exception(const std::exception& error) noexcept;

// Wynik pojedynczej zmierzonej operacji. Struktura jest mała i trywialna, aby jej zapis
// w buforze wątku nie powodował alokacji.
struct Measurement
{
    std::int64_t start_ns = 0;   // steady_now_ns() tuż przed wysłaniem operacji
    std::int64_t latency_ns = 0; // czas do otrzymania pełnej odpowiedzi (lub błędu)
    std::uint32_t rows = 0;
    Outcome outcome = Outcome::Ok;
};

struct SessionOptions
{
    std::string conninfo;
    std::string schema; // ustawiany w search_path
    std::string application_name = "profiler";
    std::chrono::milliseconds statement_timeout{30000};
};

// Pojedyncze połączenie z PostgreSQL należące do jednego wątku (obiekt nie jest wątkowo
// bezpieczny; każdy wątek obciążenia ma własną sesję). Po utracie połączenia kolejna operacja
// próbuje je odtworzyć wraz z przygotowanymi poleceniami.
class Session
{
public:
    explicit Session(SessionOptions options);

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Rejestruje polecenie przygotowane (prepared statement); jest odtwarzane po reconnect.
    void prepare(std::string name, std::string sql);

    // Wykonuje `body(pqxx::connection&)`, które zwraca liczbę przetworzonych wierszy, i mierzy
    // jego czas. Wyjątki są przechwytywane i zamieniane na Outcome; nie wychodzą na zewnątrz.
    template <typename Body> Measurement measure(Body&& body)
    {
        Measurement result;
        if (!ensure_connected())
        {
            result.start_ns = steady_now_ns();
            result.outcome = Outcome::ConnectionLost;
            return result;
        }

        result.start_ns = steady_now_ns();
        try
        {
            result.rows = static_cast<std::uint32_t>(body(*connection_));
            result.latency_ns = steady_now_ns() - result.start_ns;
        }
        catch (const std::exception& error)
        {
            result.latency_ns = steady_now_ns() - result.start_ns;
            result.outcome = classify_exception(error);
            last_error_ = error.what();
        }
        return result;
    }

    // Połączenie do zadań poza pomiarem (przygotowanie danych, migawki statystyk).
    pqxx::connection& connection();

    const std::string& last_error() const noexcept { return last_error_; }

private:
    bool ensure_connected();
    void open();

    SessionOptions options_;
    std::unique_ptr<pqxx::connection> connection_;
    std::vector<std::pair<std::string, std::string>> prepared_;
    std::string last_error_;
};

} // namespace profiler
