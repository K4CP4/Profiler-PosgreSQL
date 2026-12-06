#include "catalog/database_def.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <regex>
#include <sstream>

#include <nlohmann/json.hpp>

namespace profiler
{

namespace
{

using nlohmann::json;
namespace fs = std::filesystem;

constexpr std::array<SchemaVariant, 3> kVariants{SchemaVariant::Nf1, SchemaVariant::Nf2,
                                                 SchemaVariant::Nf3};
constexpr std::array<Scenario, 3> kScenarios{Scenario::JoinRead, Scenario::WriteTx,
                                             Scenario::Analytical};

std::size_t index_of(SchemaVariant variant) noexcept
{
    return static_cast<std::size_t>(variant);
}

std::string read_text(const fs::path& path)
{
    std::ifstream stream(path);
    if (!stream)
    {
        throw CatalogError("brak pliku " + path.string());
    }
    std::ostringstream content;
    content << stream.rdbuf();
    return content.str();
}

[[noreturn]] void fail(const std::string& where, const std::string& message)
{
    throw CatalogError(where + ": " + message);
}

const json& require(const json& object, const char* key, const std::string& where)
{
    if (!object.is_object() || !object.contains(key))
    {
        fail(where, std::string("brak pola '") + key + "'");
    }
    return object.at(key);
}

Bound parse_bound(const json& value, const std::string& where)
{
    Bound bound;
    if (value.is_number_integer())
    {
        bound.value = value.get<std::int64_t>();
    }
    else if (value.is_string())
    {
        bound.is_size = true;
        bound.size = value.get<std::string>();
    }
    else
    {
        fail(where, "granica musi być liczbą całkowitą albo nazwą rozmiaru");
    }
    return bound;
}

GenSpec parse_gen(const json& spec, const std::string& where)
{
    GenSpec gen;
    const std::string kind = require(spec, "kind", where).get<std::string>();
    if (kind == "int")
    {
        gen.kind = GenKind::Int;
        gen.min = parse_bound(require(spec, "min", where), where + ".min");
        gen.max = parse_bound(require(spec, "max", where), where + ".max");
    }
    else if (kind == "float")
    {
        gen.kind = GenKind::Float;
        gen.float_min = require(spec, "min", where).get<double>();
        gen.float_max = require(spec, "max", where).get<double>();
    }
    else if (kind == "text")
    {
        gen.kind = GenKind::Text;
        gen.format = require(spec, "format", where).get<std::string>();
        gen.min = parse_bound(require(spec, "min", where), where + ".min");
        gen.max = parse_bound(require(spec, "max", where), where + ".max");
    }
    else if (kind == "choice")
    {
        gen.kind = GenKind::Choice;
        gen.values = require(spec, "values", where).get<std::vector<std::string>>();
        if (gen.values.empty())
        {
            fail(where, "lista 'values' nie może być pusta");
        }
    }
    else if (kind == "date")
    {
        gen.kind = GenKind::Date;
        gen.from = require(spec, "from", where).get<std::string>();
        gen.days = require(spec, "days", where).get<int>();
        if (gen.days < 1 || !std::regex_match(gen.from, std::regex(R"(\d{4}-\d{2}-\d{2})")))
        {
            fail(where, "data wymaga 'from' (RRRR-MM-DD) i 'days' >= 1");
        }
    }
    else if (kind == "seq")
    {
        gen.kind = GenKind::Seq;
    }
    else
    {
        fail(where, "nieznany rodzaj generatora '" + kind + "' (int, float, text, choice, date, seq)");
    }

    if (spec.contains("count"))
    {
        const auto count = spec.at("count").get<std::vector<int>>();
        if (count.size() != 2 || count[0] < 1 || count[1] < count[0])
        {
            fail(where, "'count' to para [min, max], min >= 1");
        }
        gen.is_list = true;
        gen.count_min = count[0];
        gen.count_max = count[1];
        gen.sorted = spec.value("sorted", false);
    }
    return gen;
}

Arg parse_arg(const json& value, const std::string& where)
{
    Arg arg;
    if (value.is_string())
    {
        const std::string text = value.get<std::string>();
        if (!text.starts_with('$') || text.size() < 2)
        {
            fail(where, "argument tekstowy musi być odwołaniem do zmiennej ($nazwa)");
        }
        arg.is_ref = true;
        arg.ref = text.substr(1);
    }
    else
    {
        arg.gen = parse_gen(value, where);
        if (arg.gen.is_list)
        {
            fail(where, "argument nie może być listą (użyj zmiennej i pętli foreach)");
        }
    }
    return arg;
}

std::vector<Step> parse_steps(const json& steps, const std::string& where)
{
    if (!steps.is_array() || steps.empty())
    {
        fail(where, "'steps' musi być niepustą tablicą");
    }
    std::vector<Step> result;
    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        const json& item = steps[i];
        const std::string at = where + "[" + std::to_string(i) + "]";
        Step step;
        if (item.contains("foreach"))
        {
            step.foreach_list = item.at("foreach").get<std::string>();
            step.item_name = require(item, "as", at).get<std::string>();
            step.body = parse_steps(require(item, "steps", at), at + ".steps");
        }
        else
        {
            step.query = require(item, "query", at).get<std::string>();
            const json empty = json::array();
            const json& args = item.contains("args") ? item.at("args") : empty;
            for (std::size_t a = 0; a < args.size(); ++a)
            {
                step.args.push_back(parse_arg(args[a], at + ".args[" + std::to_string(a) + "]"));
            }
        }
        result.push_back(std::move(step));
    }
    return result;
}

Operation parse_operation(const std::string& name, const json& spec)
{
    const std::string where = "operations." + name;
    Operation op;
    op.name = name;
    op.write = spec.value("write", false);

    if (spec.contains("vars"))
    {
        for (const auto& [var, gen] : spec.at("vars").items())
        {
            op.vars[var] = parse_gen(gen, where + ".vars." + var);
        }
    }

    std::vector<Step> common;
    if (spec.contains("query")) // skrót dla operacji jednokrokowej
    {
        json step = {{"query", spec.at("query")}};
        if (spec.contains("args"))
        {
            step["args"] = spec.at("args");
        }
        common = parse_steps(json::array({step}), where);
    }
    else if (spec.contains("steps"))
    {
        common = parse_steps(spec.at("steps"), where + ".steps");
    }

    for (const SchemaVariant variant : kVariants)
    {
        const std::string key(to_string(variant));
        const json* override_steps = nullptr;
        if (spec.contains("variants") && spec.at("variants").contains(key))
        {
            override_steps = &require(spec.at("variants").at(key), "steps", where + ".variants." + key);
        }
        if (override_steps != nullptr)
        {
            op.steps[index_of(variant)] = parse_steps(*override_steps, where + ".variants." + key);
        }
        else if (!common.empty())
        {
            op.steps[index_of(variant)] = common;
        }
        else
        {
            fail(where, "brak kroków dla wariantu " + key + " (podaj 'query' albo 'steps')");
        }
    }
    return op;
}

int max_placeholder(const std::string& sql)
{
    int highest = 0;
    static const std::regex pattern(R"(\$([0-9]+))");
    for (std::sregex_iterator it(sql.begin(), sql.end(), pattern), end; it != end; ++it)
    {
        highest = std::max(highest, std::stoi((*it)[1].str()));
    }
    return highest;
}

void collect_queries(const std::vector<Step>& steps, std::set<std::string>& out)
{
    for (const Step& step : steps)
    {
        if (!step.query.empty())
        {
            out.insert(step.query);
        }
        collect_queries(step.body, out);
    }
}

struct Scope
{
    std::set<std::string> scalars;
    std::set<std::string> lists;
    bool in_loop = false;
};

void validate_bound(const DatabaseDef& def, const Bound& bound, const std::string& where)
{
    if (bound.is_size && !def.sizes.contains(bound.size))
    {
        fail(where, "nieznany rozmiar '" + bound.size + "' (zdefiniuj go w sekcji 'sizes')");
    }
}

void validate_gen(const DatabaseDef& def, const GenSpec& gen, const std::string& where)
{
    if (gen.kind == GenKind::Int || gen.kind == GenKind::Text)
    {
        validate_bound(def, gen.min, where + ".min");
        validate_bound(def, gen.max, where + ".max");
        if (!gen.min.is_size && !gen.max.is_size && gen.max.value < gen.min.value)
        {
            fail(where, "max < min");
        }
    }
}

void validate_steps(const DatabaseDef& def, const Operation& op, SchemaVariant variant,
                    const std::vector<Step>& steps, Scope scope, const std::string& where)
{
    const auto& queries = def.queries[index_of(variant)];
    for (const Step& step : steps)
    {
        if (!step.foreach_list.empty())
        {
            if (!scope.lists.contains(step.foreach_list))
            {
                fail(where, "pętla po nieznanej liście '" + step.foreach_list + "'");
            }
            Scope inner = scope;
            inner.in_loop = true;
            inner.scalars.insert(step.item_name);
            validate_steps(def, op, variant, step.body, inner, where);
            continue;
        }

        const auto query = queries.find(step.query);
        if (query == queries.end())
        {
            fail(where, "zapytanie '" + step.query + "' nie istnieje w " +
                            std::string(to_string(variant)) + "/queries.sql");
        }
        const int expected = max_placeholder(query->second);
        if (static_cast<int>(step.args.size()) != expected)
        {
            fail(where, "zapytanie '" + step.query + "' w " + std::string(to_string(variant)) + " ma " +
                            std::to_string(expected) + " parametrów, a krok podaje " +
                            std::to_string(step.args.size()));
        }
        for (const Arg& arg : step.args)
        {
            if (arg.is_ref)
            {
                const bool known = scope.scalars.contains(arg.ref) || (arg.ref == "index" && scope.in_loop);
                if (!known)
                {
                    fail(where, "nieznana zmienna '$" + arg.ref + "'");
                }
            }
            else
            {
                validate_gen(def, arg.gen, where);
            }
        }
    }
}

void validate(const DatabaseDef& def)
{
    for (const SchemaVariant variant : kVariants)
    {
        const std::string name(to_string(variant));
        for (const char* file : {"schema.sql", "indexes.sql", "queries.sql"})
        {
            if (!fs::exists(def.variant_dir(variant) / file))
            {
                fail(name, std::string("brak pliku ") + file);
            }
        }
        if (variant != SchemaVariant::Nf3 && !fs::exists(def.variant_dir(variant) / "populate.sql"))
        {
            fail(name, "brak pliku populate.sql (zapełnianie z danych 3NF)");
        }
        if (!def.queries[index_of(variant)].contains("check"))
        {
            fail(name + "/queries.sql", "brak zapytania 'check' (odcisk zawartości, taki sam we wszystkich wariantach)");
        }
    }
    if (!fs::exists(def.dir / "dane.sql"))
    {
        fail(def.id, "brak pliku dane.sql (generator danych 3NF)");
    }

    bool any_write = false;
    for (const Operation& op : def.operations)
    {
        any_write = any_write || op.write;
        const std::string where = "operations." + op.name;
        Scope scope;
        for (const auto& [var, gen] : op.vars)
        {
            validate_gen(def, gen, where + ".vars." + var);
            (gen.is_list ? scope.lists : scope.scalars).insert(var);
        }
        for (const SchemaVariant variant : kVariants)
        {
            validate_steps(def, op, variant, op.steps[index_of(variant)], scope, where);
        }
    }
    if (any_write)
    {
        for (const SchemaVariant variant : kVariants)
        {
            if (!def.queries[index_of(variant)].contains("cleanup"))
            {
                fail(std::string(to_string(variant)) + "/queries.sql",
                     "brak zapytania 'cleanup' (usuwa wiersze o identyfikatorach >= {generated_base})");
            }
        }
    }
}

} // namespace

std::map<std::string, std::string> parse_queries(const std::string& content)
{
    constexpr std::string_view kMarker = "-- name:";
    std::map<std::string, std::string> queries;
    std::string current;
    std::string body;

    const auto flush = [&]
    {
        if (!current.empty())
        {
            queries[current] = body;
        }
        body.clear();
    };

    std::istringstream stream(content);
    for (std::string line; std::getline(stream, line);)
    {
        if (line.starts_with(kMarker))
        {
            flush();
            current = line.substr(kMarker.size());
            current.erase(0, current.find_first_not_of(" \t"));
            current.erase(current.find_last_not_of(" \t\r") + 1);
        }
        else if (!current.empty() && !line.starts_with("--"))
        {
            body += line;
            body += '\n';
        }
    }
    flush();

    for (auto& [name, sql] : queries)
    {
        const auto last = sql.find_last_not_of(" \t\r\n;");
        sql = last == std::string::npos ? std::string{} : sql.substr(0, last + 1);
        if (sql.empty())
        {
            throw CatalogError("puste zapytanie: " + name);
        }
    }
    return queries;
}

std::string substitute_tokens(std::string sql, const std::map<std::string, std::string>& tokens)
{
    for (const auto& [name, value] : tokens)
    {
        const std::string pattern = "{" + name + "}";
        for (std::size_t pos = sql.find(pattern); pos != std::string::npos; pos = sql.find(pattern, pos + value.size()))
        {
            sql.replace(pos, pattern.size(), value);
        }
    }
    return sql;
}

std::int64_t DatabaseDef::size(const std::string& name, int scale) const
{
    const auto it = sizes.find(name);
    if (it == sizes.end())
    {
        throw CatalogError("nieznany rozmiar '" + name + "' w bazie " + id);
    }
    return it->second.scaled ? it->second.base * scale : it->second.base;
}

std::map<std::string, std::string> DatabaseDef::tokens(int scale, std::uint64_t seed) const
{
    std::map<std::string, std::string> result;
    for (const auto& [name, formula] : sizes)
    {
        result[name] = std::to_string(size(name, scale));
    }
    result["scale"] = std::to_string(scale);
    result["seed"] = std::to_string(seed);
    result["generated_base"] = std::to_string(kGeneratedBase);
    return result;
}

std::filesystem::path DatabaseDef::variant_dir(SchemaVariant variant) const
{
    return dir / std::string(to_string(variant));
}

std::string DatabaseDef::read_sql(SchemaVariant variant, const std::string& file) const
{
    return read_text(variant_dir(variant) / file);
}

std::string DatabaseDef::read_data_script() const
{
    return read_text(dir / "dane.sql");
}

const std::vector<std::pair<std::size_t, int>>& DatabaseDef::mix(Scenario scenario) const
{
    return mixes[static_cast<std::size_t>(scenario)];
}

std::set<std::string> DatabaseDef::queries_used(SchemaVariant variant, Scenario scenario) const
{
    std::set<std::string> used;
    for (const auto& [op, weight] : mix(scenario))
    {
        collect_queries(operations[op].steps[index_of(variant)], used);
    }
    return used;
}

const DatabaseDef* Catalog::find(const std::string& id) const
{
    const auto it = std::ranges::find(databases, id, &DatabaseDef::id);
    return it == databases.end() ? nullptr : &*it;
}

DatabaseDef load_database(const std::filesystem::path& dir)
{
    json manifest;
    try
    {
        manifest = json::parse(read_text(dir / "baza.json"));
    }
    catch (const json::parse_error& error)
    {
        fail("baza.json", std::string("błąd składni JSON: ") + error.what());
    }

    DatabaseDef def;
    def.dir = dir;
    try
    {
        def.id = require(manifest, "id", "baza.json").get<std::string>();
        if (!std::regex_match(def.id, std::regex("[a-z][a-z0-9_]{0,30}")))
        {
            fail("baza.json", "id musi mieć postać [a-z][a-z0-9_]* (jest nazwą bazy w PostgreSQL)");
        }
        if (def.id != dir.filename().string())
        {
            fail("baza.json", "id '" + def.id + "' musi być równe nazwie katalogu '" + dir.filename().string() + "'");
        }
        def.title = require(manifest, "title", "baza.json").get<std::string>();
        def.description = manifest.value("description", "");

        for (const auto& [name, value] : require(manifest, "sizes", "baza.json").items())
        {
            SizeFormula formula;
            if (value.is_number_integer())
            {
                formula.base = value.get<std::int64_t>();
            }
            else if (value.is_string() && std::regex_match(value.get<std::string>(), std::regex(R"(\d+\*scale)")))
            {
                formula.scaled = true;
                formula.base = std::stoll(value.get<std::string>());
            }
            else
            {
                fail("sizes." + name, "wartość to liczba albo tekst 'N*scale'");
            }
            if (formula.base < 1)
            {
                fail("sizes." + name, "rozmiar musi być dodatni");
            }
            def.sizes[name] = formula;
        }

        for (const SchemaVariant variant : kVariants)
        {
            def.queries[index_of(variant)] = parse_queries(read_text(def.variant_dir(variant) / "queries.sql"));
        }

        for (const auto& [name, spec] : require(manifest, "operations", "baza.json").items())
        {
            def.operations.push_back(parse_operation(name, spec));
        }
        if (def.operations.empty())
        {
            fail("baza.json", "brak operacji");
        }

        const json& scenarios = require(manifest, "scenarios", "baza.json");
        for (const Scenario scenario : kScenarios)
        {
            const std::string key(to_string(scenario));
            const json& mix = require(scenarios, key.c_str(), "scenarios");
            if (!mix.is_object() || mix.empty())
            {
                fail("scenarios." + key, "podaj niepustą mapę operacja -> waga");
            }
            for (const auto& [op_name, weight] : mix.items())
            {
                const auto op = std::ranges::find(def.operations, op_name, &Operation::name);
                if (op == def.operations.end())
                {
                    fail("scenarios." + key, "nieznana operacja '" + op_name + "'");
                }
                if (!weight.is_number_integer() || weight.get<int>() < 1)
                {
                    fail("scenarios." + key, "waga operacji '" + op_name + "' musi być liczbą całkowitą >= 1");
                }
                def.mixes[static_cast<std::size_t>(scenario)].emplace_back(
                    static_cast<std::size_t>(op - def.operations.begin()), weight.get<int>());
            }
        }
        validate(def);
    }
    catch (const json::exception& error)
    {
        fail(dir.filename().string(), std::string("niepoprawna struktura baza.json: ") + error.what());
    }
    catch (const CatalogError& error)
    {
        throw CatalogError(dir.filename().string() + ": " + error.what());
    }
    return def;
}

Catalog load_catalog(const std::filesystem::path& root)
{
    Catalog catalog;
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (const auto& entry : fs::directory_iterator(root, ec))
    {
        const std::string name = entry.path().filename().string();
        if (entry.is_directory() && !name.starts_with('_') && !name.starts_with('.'))
        {
            dirs.push_back(entry.path());
        }
    }
    std::ranges::sort(dirs);
    for (const fs::path& dir : dirs)
    {
        try
        {
            catalog.databases.push_back(load_database(dir));
        }
        catch (const std::exception& error)
        {
            const std::string message = error.what();
            const std::string name = dir.filename().string();
            catalog.errors.push_back(message.starts_with(name) ? message : name + ": " + message);
        }
    }
    return catalog;
}

} // namespace profiler
