#pragma once

#include <filesystem>
#include <format>
#include <iterator>
#include <string>
#include <string_view>

struct gzFile_s;

namespace profiler
{

// Buforowany zapis CSV, opcjonalnie kompresowany gzipem (pandas czyta .csv.gz bez zmian).
// Zapis odbywa się w dużych porcjach, aby nie zakłócać pomiarów częstymi wywołaniami systemowymi.
class CsvWriter
{
public:
    // Dopisuje rozszerzenie ".csv" lub ".csv.gz" do `base` i zapisuje wiersz nagłówka.
    CsvWriter(const std::filesystem::path& base, bool gzip, std::string_view header);
    ~CsvWriter();

    CsvWriter(const CsvWriter&) = delete;
    CsvWriter& operator=(const CsvWriter&) = delete;

    // Jeden wiersz; `format` musi zawierać końcowy "\n", np. "{},{},{}\n".
    template <typename... Args> void write(std::format_string<Args...> format, Args&&... args)
    {
        std::format_to(std::back_inserter(buffer_), format, std::forward<Args>(args)...);
        if (buffer_.size() >= kFlushThreshold)
        {
            flush();
        }
    }

    // Zamyka plik i zgłasza błędy zapisu (destruktor je tylko połyka).
    void close();

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    static constexpr std::size_t kFlushThreshold = 1U << 16;

    void flush();

    std::filesystem::path path_;
    bool gzip_;
    std::string buffer_;
    gzFile_s* gz_ = nullptr;
    std::FILE* plain_ = nullptr;
};

} // namespace profiler
