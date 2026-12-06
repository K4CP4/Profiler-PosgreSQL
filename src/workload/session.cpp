#include "workload/session.hpp"

#include "util/log.hpp"

namespace profiler
{

std::string_view to_string(Outcome outcome) noexcept
{
    switch (outcome)
    {
    case Outcome::Ok:
        return "ok";
    case Outcome::SerializationFailure:
        return "serialization_failure";
    case Outcome::Deadlock:
        return "deadlock";
    case Outcome::Timeout:
        return "timeout";
    case Outcome::ConnectionLost:
        return "connection_lost";
    case Outcome::OtherError:
        return "error";
    }
    return "error";
}

Outcome classify_exception(const std::exception& error) noexcept
{
    if (dynamic_cast<const pqxx::serialization_failure*>(&error) != nullptr)
    {
        return Outcome::SerializationFailure;
    }
    if (dynamic_cast<const pqxx::deadlock_detected*>(&error) != nullptr)
    {
        return Outcome::Deadlock;
    }
    if (dynamic_cast<const pqxx::broken_connection*>(&error) != nullptr)
    {
        return Outcome::ConnectionLost;
    }
    if (const auto* sql_error = dynamic_cast<const pqxx::sql_error*>(&error))
    {
        const std::string_view state = sql_error->sqlstate();
        if (state == "57014") // query_canceled (statement_timeout)
        {
            return Outcome::Timeout;
        }
        if (state.starts_with("08") || state.starts_with("57P")) // błąd połączenia, shutdown
        {
            return Outcome::ConnectionLost;
        }
    }
    return Outcome::OtherError;
}

Session::Session(SessionOptions options) : options_(std::move(options))
{
    open();
}

void Session::open()
{
    connection_ = std::make_unique<pqxx::connection>(options_.conninfo);

    pqxx::nontransaction setup{*connection_};
    if (!options_.schema.empty())
    {
        setup.exec("SET search_path TO " + connection_->quote_name(options_.schema) + ", public")
            .no_rows();
    }
    setup.exec("SET application_name TO " + connection_->quote(options_.application_name))
        .no_rows();
    setup.exec("SET statement_timeout TO " + std::to_string(options_.statement_timeout.count()))
        .no_rows();
    setup.commit();

    for (const auto& [name, sql] : prepared_)
    {
        connection_->prepare(name, sql);
    }
}

void Session::prepare(std::string name, std::string sql)
{
    connection_->prepare(name, sql);
    prepared_.emplace_back(std::move(name), std::move(sql));
}

bool Session::ensure_connected()
{
    if (connection_ && connection_->is_open())
    {
        return true;
    }
    try
    {
        open();
        return true;
    }
    catch (const std::exception& error)
    {
        last_error_ = error.what();
        log::debug("Nie udało się odtworzyć połączenia: {}", error.what());
        return false;
    }
}

pqxx::connection& Session::connection()
{
    return *connection_;
}

} // namespace profiler
