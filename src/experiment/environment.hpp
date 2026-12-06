#pragma once

#include <nlohmann/json_fwd.hpp>

namespace profiler
{

// Opis maszyny i wersji programu zapisywany z każdym przebiegiem (host, jądro, CPU, RAM,
// kompilator, commit profilera), aby wyniki dało się odtworzyć i porównać.
nlohmann::json collect_environment();

} // namespace profiler
