#include "workload/operations.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <map>

#include "workload/dataset_loader.hpp"

namespace profiler
{

OperationMix OperationMix::for_scenario(const DatabaseDef& def, Scenario scenario)
{
    return {def.mix(scenario)};
}

std::size_t OperationMix::pick(std::mt19937_64& rng) const
{
    int total = 0;
    for (const auto& entry : entries)
    {
        total += entry.second;
    }
    int roll = std::uniform_int_distribution<int>(0, total - 1)(rng);
    for (const auto& [operation, weight] : entries)
    {
        if (roll < weight)
        {
            return operation;
        }
        roll -= weight;
    }
    return entries.back().first;
}

OperationExecutor::OperationExecutor(Session& session, const DatabaseDef& def, SchemaVariant variant,
                                     int scale, int thread_index, std::uint64_t seed)
    : session_(session), def_(def), variant_(variant), scale_(scale),
      rng_(seed * 1'000'003ULL + static_cast<std::uint64_t>(thread_index)),
      next_seq_(kGeneratedBase + thread_index * kGeneratedPerThread)
{
}

namespace
{

struct Scope
{
    std::map<std::string, Value> scalars;
    std::map<std::string, std::vector<Value>> lists;
};

std::int64_t resolve(const DatabaseDef& def, const Bound& bound, int scale)
{
    return bound.is_size ? def.size(bound.size, scale) : bound.value;
}

Value generate(const DatabaseDef& def, const GenSpec& gen, int scale, std::mt19937_64& rng,
               std::int64_t& next_seq)
{
    switch (gen.kind)
    {
    case GenKind::Int:
        return std::uniform_int_distribution<std::int64_t>(resolve(def, gen.min, scale),
                                                           resolve(def, gen.max, scale))(rng);
    case GenKind::Float:
        return std::uniform_real_distribution<double>(gen.float_min, gen.float_max)(rng);
    case GenKind::Text:
    {
        const auto number = std::uniform_int_distribution<std::int64_t>(
            resolve(def, gen.min, scale), resolve(def, gen.max, scale))(rng);
        char buffer[128];
        std::snprintf(buffer, sizeof buffer, gen.format.c_str(), static_cast<int>(number));
        return std::string(buffer);
    }
    case GenKind::Choice:
        return gen.values[std::uniform_int_distribution<std::size_t>(0, gen.values.size() - 1)(rng)];
    case GenKind::Date:
    {
        const int year = std::stoi(gen.from.substr(0, 4));
        const unsigned month = static_cast<unsigned>(std::stoi(gen.from.substr(5, 2)));
        const unsigned day = static_cast<unsigned>(std::stoi(gen.from.substr(8, 2)));
        const std::chrono::sys_days start{std::chrono::year{year} / month / day};
        const std::chrono::sys_days chosen =
            start + std::chrono::days{std::uniform_int_distribution<int>(0, gen.days - 1)(rng)};
        return std::format("{:%Y-%m-%d} 00:00:00", chosen);
    }
    case GenKind::Seq:
        return next_seq++;
    }
    return std::int64_t{0};
}

pqxx::params to_params(const std::vector<Value>& values)
{
    pqxx::params params;
    for (const Value& value : values)
    {
        std::visit([&params](const auto& item) { params.append(item); }, value);
    }
    return params;
}

} // namespace

std::vector<BuiltStatement> OperationExecutor::build(std::size_t operation)
{
    const Operation& op = def_.operations[operation];
    Scope scope;
    for (const auto& [name, gen] : op.vars)
    {
        if (gen.is_list)
        {
            const int count = std::uniform_int_distribution<int>(gen.count_min, gen.count_max)(rng_);
            std::vector<Value> list;
            for (int i = 0; i < count; ++i)
            {
                list.push_back(generate(def_, gen, scale_, rng_, next_seq_));
            }
            if (gen.sorted)
            {
                std::ranges::sort(list); // jednolity porządek blokad ogranicza zakleszczenia
            }
            scope.lists[name] = std::move(list);
        }
        else
        {
            scope.scalars[name] = generate(def_, gen, scale_, rng_, next_seq_);
        }
    }

    std::vector<BuiltStatement> built;
    const auto run = [&](const auto& self, const std::vector<Step>& steps, Scope& current) -> void
    {
        for (const Step& step : steps)
        {
            if (!step.foreach_list.empty())
            {
                const std::vector<Value> items = current.lists.at(step.foreach_list);
                for (std::size_t i = 0; i < items.size(); ++i)
                {
                    current.scalars[step.item_name] = items[i];
                    current.scalars["index"] = static_cast<std::int64_t>(i + 1);
                    self(self, step.body, current);
                }
                continue;
            }
            std::vector<Value> values;
            for (const Arg& arg : step.args)
            {
                values.push_back(arg.is_ref ? current.scalars.at(arg.ref)
                                            : generate(def_, arg.gen, scale_, rng_, next_seq_));
            }
            built.push_back({step.query, to_params(values)});
        }
    };
    run(run, op.steps[static_cast<std::size_t>(variant_)], scope);
    return built;
}

Measurement OperationExecutor::execute(std::size_t operation)
{
    const bool write = def_.operations[operation].write;
    const std::vector<BuiltStatement> statements = build(operation);

    return session_.measure(
        [&](pqxx::connection& connection) -> std::size_t
        {
            std::size_t rows = 0;
            if (write)
            {
                pqxx::work tx{connection};
                for (const BuiltStatement& statement : statements)
                {
                    rows += tx.exec(pqxx::prepped{statement.query}, statement.params).affected_rows();
                }
                tx.commit();
            }
            else
            {
                pqxx::nontransaction tx{connection};
                for (const BuiltStatement& statement : statements)
                {
                    rows += tx.exec(pqxx::prepped{statement.query}, statement.params).affected_rows();
                }
            }
            return rows;
        });
}

void cleanup_generated(const std::string& db_conninfo, const DatabaseDef& def, SchemaVariant variant)
{
    const auto& queries = def.queries[static_cast<std::size_t>(variant)];
    if (const auto it = queries.find("cleanup"); it != queries.end())
    {
        pqxx::connection connection{db_conninfo};
        pqxx::nontransaction tx{connection};
        tx.exec("SET search_path TO " + connection.quote_name(to_string(variant)));
        tx.exec(substitute_tokens(it->second, def.tokens(1, 0)));
    }
    dataset::analyze_schema(db_conninfo, variant);
}

} // namespace profiler
