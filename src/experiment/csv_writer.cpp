#include "experiment/csv_writer.hpp"

#include <cstdio>
#include <stdexcept>

#include <zlib.h>

namespace profiler
{

CsvWriter::CsvWriter(const std::filesystem::path& base, bool gzip, std::string_view header)
    : path_(base), gzip_(gzip)
{
    path_ += gzip ? ".csv.gz" : ".csv";

    if (gzip)
    {
        gz_ = gzopen(path_.c_str(), "wb4");
        if (gz_ != nullptr)
        {
            gzbuffer(gz_, 1U << 18);
        }
    }
    else
    {
        plain_ = std::fopen(path_.c_str(), "wb");
    }
    if (gz_ == nullptr && plain_ == nullptr)
    {
        throw std::runtime_error("Nie można utworzyć pliku " + path_.string());
    }

    buffer_.reserve(kFlushThreshold + 4096);
    buffer_.append(header).push_back('\n');
}

CsvWriter::~CsvWriter()
{
    try
    {
        close();
    }
    catch (...)
    {
    }
}

void CsvWriter::flush()
{
    if (buffer_.empty())
    {
        return;
    }
    const bool ok = gz_ != nullptr
                        ? gzwrite(gz_, buffer_.data(), static_cast<unsigned>(buffer_.size())) ==
                              static_cast<int>(buffer_.size())
                        : std::fwrite(buffer_.data(), 1, buffer_.size(), plain_) == buffer_.size();
    buffer_.clear();
    if (!ok)
    {
        throw std::runtime_error("Błąd zapisu pliku " + path_.string());
    }
}

void CsvWriter::close()
{
    if (gz_ == nullptr && plain_ == nullptr)
    {
        return;
    }
    bool ok = true;
    try
    {
        flush();
    }
    catch (...)
    {
        ok = false;
    }
    if (gz_ != nullptr)
    {
        ok = gzclose(gz_) == Z_OK && ok;
        gz_ = nullptr;
    }
    else
    {
        ok = std::fclose(plain_) == 0 && ok;
        plain_ = nullptr;
    }
    if (!ok)
    {
        throw std::runtime_error("Błąd zapisu pliku " + path_.string());
    }
}

} // namespace profiler
