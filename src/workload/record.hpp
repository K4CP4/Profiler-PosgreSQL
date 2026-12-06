#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "workload/session.hpp"

namespace profiler
{

// Jeden wiersz surowych wyników: pojedyncza zmierzona operacja jednego wątku.
struct Record
{
    std::int64_t start_ns = 0;
    std::int64_t latency_ns = 0;
    std::uint32_t rows = 0;
    Outcome outcome = Outcome::Ok;
    std::uint8_t operation = 0; // indeks operacji w DatabaseDef::operations
    std::uint16_t thread = 0;
};

// Bufor rekordów jednego wątku. Rośnie blokami o stałym rozmiarze, więc dopisanie rekordu nie
// kopiuje wcześniejszych danych (nie zakłóca czasu kolejnych operacji) i nie wymaga blokad.
class RecordBuffer
{
public:
    static constexpr std::size_t kBlockSize = 1U << 16;

    void push(const Record& record)
    {
        const std::size_t offset = size_ % kBlockSize;
        if (offset == 0)
        {
            blocks_.push_back(std::make_unique_for_overwrite<Record[]>(kBlockSize));
        }
        blocks_.back()[offset] = record;
        ++size_;
    }

    std::size_t size() const noexcept { return size_; }

    const Record& operator[](std::size_t index) const
    {
        return blocks_[index / kBlockSize][index % kBlockSize];
    }

private:
    std::vector<std::unique_ptr<Record[]>> blocks_;
    std::size_t size_ = 0;
};

} // namespace profiler
