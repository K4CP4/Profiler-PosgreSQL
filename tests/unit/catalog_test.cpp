#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>

#include "catalog/database_def.hpp"
#include "workload/operations.hpp"

namespace
{

namespace fs = std::filesystem;
using namespace profiler;

const fs::path kBazy = fs::path(PROFILER_SOURCE_DIR) / "bazy";

std::string read_file(const fs::path& path)
{
    std::ifstream stream(path);
    std::ostringstream content;
    content << stream.rdbuf();
    return content.str();
}

void write_file(const fs::path& path, const std::string& content)
{
    std::ofstream(path) << content;
}

// Kopia wybranej bazy w katalogu tymczasowym, do psucia w testach walidacji.
class BrokenCopy
{
public:
    explicit BrokenCopy(const std::string& id)
        : root_(fs::temp_directory_path() / ("profiler_catalog_test_" + id))
    {
        fs::remove_all(root_);
        fs::create_directories(root_);
        fs::copy(kBazy / id, root_ / id, fs::copy_options::recursive);
        dir = root_ / id;
    }
    ~BrokenCopy() { fs::remove_all(root_); }

    fs::path dir;

private:
    fs::path root_;
};

std::string load_error(const fs::path& dir)
{
    try
    {
        load_database(dir);
    }
    catch (const CatalogError& error)
    {
        return error.what();
    }
    return {};
}

} // namespace

TEST(Queries, ParsesNamedStatementsAndDropsComments)
{
    const auto queries = parse_queries("-- nagłówek pliku\n"
                                       "-- name: first\n"
                                       "-- opis zapytania\n"
                                       "SELECT 1\n"
                                       "FROM t;\n"
                                       "\n"
                                       "-- name:  second \n"
                                       "SELECT $1;\n");

    ASSERT_EQ(queries.size(), 2u);
    EXPECT_EQ(queries.at("first"), "SELECT 1\nFROM t");
    EXPECT_EQ(queries.at("second"), "SELECT $1");
}

TEST(Queries, RejectsEmptyStatement)
{
    EXPECT_THROW(parse_queries("-- name: empty\n-- tylko komentarz\n"), CatalogError);
}

TEST(Tokens, SubstitutesKnownNamesAndKeepsOtherBraces)
{
    const std::map<std::string, std::string> tokens{{"rows", "42"}, {"seed", "7"}};
    EXPECT_EQ(substitute_tokens("n={rows} s={seed} again {rows} json {\"a\": 1} {unknown}", tokens),
              "n=42 s=7 again 42 json {\"a\": 1} {unknown}");
}

// Umowa dla każdej bazy w katalogu bazy/: poprawna definicja, komplet scenariuszy i identyczny
// zestaw operacji dla wszystkich trzech wariantów normalizacji.
TEST(Catalog, ShippedDatabasesAreValid)
{
    const Catalog catalog = load_catalog(kBazy);

    EXPECT_TRUE(catalog.errors.empty()) << (catalog.errors.empty() ? "" : catalog.errors.front());
    for (const char* id : {"sklep", "pilka", "iot"})
    {
        const DatabaseDef* def = catalog.find(id);
        ASSERT_NE(def, nullptr) << id;
        EXPECT_EQ(def->database_name(), std::string("profiler_") + id);
        EXPECT_FALSE(def->title.empty());
        EXPECT_FALSE(def->description.empty());
        for (const Scenario scenario : {Scenario::JoinRead, Scenario::WriteTx, Scenario::Analytical})
        {
            EXPECT_FALSE(def->mix(scenario).empty()) << id << "/" << to_string(scenario);
        }
    }
}

TEST(Catalog, SizesScaleWithTheScaleFactor)
{
    const DatabaseDef def = load_database(kBazy / "sklep");

    EXPECT_EQ(def.size("customers", 1), 1000);
    EXPECT_EQ(def.size("customers", 5), 5000);
    EXPECT_EQ(def.size("categories", 5), 20);
    EXPECT_EQ(def.tokens(2, 9).at("orders"), "20000");
    EXPECT_EQ(def.tokens(2, 9).at("seed"), "9");
    EXPECT_THROW(def.size("nonexistent", 1), CatalogError);
}

TEST(Catalog, SkipsUnderscoreDirectoriesAndReportsBrokenOnes)
{
    const fs::path root = fs::temp_directory_path() / "profiler_catalog_test_skip";
    fs::remove_all(root);
    fs::create_directories(root / "_szablon");
    fs::create_directories(root / "zepsuta");
    write_file(root / "zepsuta" / "baza.json", "{ nie json");
    fs::copy(kBazy / "iot", root / "iot", fs::copy_options::recursive);

    const Catalog catalog = load_catalog(root);

    ASSERT_EQ(catalog.databases.size(), 1u);
    EXPECT_EQ(catalog.databases.front().id, "iot");
    ASSERT_EQ(catalog.errors.size(), 1u);
    EXPECT_NE(catalog.errors.front().find("zepsuta"), std::string::npos);
    fs::remove_all(root);
}

TEST(CatalogValidation, RejectsIdDifferentFromDirectoryName)
{
    BrokenCopy copy("iot");
    std::string manifest = read_file(copy.dir / "baza.json");
    const std::string id = "\"id\": \"iot\"";
    manifest.replace(manifest.find(id), id.size(), "\"id\": \"inna\"");
    write_file(copy.dir / "baza.json", manifest);

    EXPECT_NE(load_error(copy.dir).find("nazwie katalogu"), std::string::npos);
}

TEST(CatalogValidation, RejectsMissingCheckQuery)
{
    BrokenCopy copy("iot");
    const std::string queries = read_file(copy.dir / "nf2" / "queries.sql");
    write_file(copy.dir / "nf2" / "queries.sql", queries.substr(0, queries.find("-- name: check")));

    EXPECT_NE(load_error(copy.dir).find("check"), std::string::npos);
}

TEST(CatalogValidation, RejectsOperationWithWrongArgumentCount)
{
    BrokenCopy copy("iot");
    std::string manifest = read_file(copy.dir / "baza.json");
    const std::string args = "\"args\": [{\"kind\": \"int\", \"min\": 1, \"max\": \"sensors\"}]";
    manifest.replace(manifest.find(args), args.size(), "\"args\": []");
    write_file(copy.dir / "baza.json", manifest);

    EXPECT_NE(load_error(copy.dir).find("parametr"), std::string::npos);
}

TEST(CatalogValidation, RejectsUnknownSizeAndScenarioOperation)
{
    BrokenCopy copy("iot");
    std::string manifest = read_file(copy.dir / "baza.json");
    const std::string bound = "\"max\": \"sensors\"";
    manifest.replace(manifest.find(bound), bound.size(), "\"max\": \"nieznany\"");
    write_file(copy.dir / "baza.json", manifest);
    EXPECT_NE(load_error(copy.dir).find("nieznany rozmiar"), std::string::npos);

    BrokenCopy other("iot");
    manifest = read_file(other.dir / "baza.json");
    const std::string weight = "\"add_readings\": 100";
    manifest.replace(manifest.find(weight), weight.size(), "\"brak_operacji\": 100");
    write_file(other.dir / "baza.json", manifest);
    EXPECT_NE(load_error(other.dir).find("nieznana operacja"), std::string::npos);
}

TEST(OperationMix, FollowsConfiguredWeights)
{
    const DatabaseDef def = load_database(kBazy / "sklep");
    const auto mix = OperationMix::for_scenario(def, Scenario::Analytical);
    std::mt19937_64 rng(1);
    std::map<std::string, int> counts;
    constexpr int kDraws = 100000;

    for (int i = 0; i < kDraws; ++i)
    {
        ++counts[def.operations[mix.pick(rng)].name];
    }

    EXPECT_NEAR(counts["analytical"], 0.34 * kDraws, 0.01 * kDraws);
    EXPECT_NEAR(counts["analytical_monthly"], 0.33 * kDraws, 0.01 * kDraws);
    EXPECT_NEAR(counts["analytical_top_customers"], 0.33 * kDraws, 0.01 * kDraws);
}

TEST(OperationMix, SingleOperationScenarioNeverPicksAnythingElse)
{
    const DatabaseDef def = load_database(kBazy / "pilka");
    const auto mix = OperationMix::for_scenario(def, Scenario::WriteTx);
    std::mt19937_64 rng(2);

    for (int i = 0; i < 1000; ++i)
    {
        ASSERT_EQ(def.operations[mix.pick(rng)].name, "new_transfer");
    }
}

TEST(Catalog, QueriesUsedByScenarioDifferPerVariant)
{
    const DatabaseDef def = load_database(kBazy / "sklep");

    const auto nf3 = def.queries_used(SchemaVariant::Nf3, Scenario::WriteTx);
    EXPECT_TRUE(nf3.contains("insert_order"));
    EXPECT_TRUE(nf3.contains("insert_line"));
    EXPECT_TRUE(nf3.contains("update_stock"));
    EXPECT_FALSE(nf3.contains("check"));
    EXPECT_FALSE(nf3.contains("cleanup"));
    EXPECT_FALSE(def.queries_used(SchemaVariant::Nf1, Scenario::WriteTx).contains("insert_order"));
}
