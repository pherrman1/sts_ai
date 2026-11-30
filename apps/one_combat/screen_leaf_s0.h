#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "game/GameContext.h"
namespace one_combat {
nlohmann::json screenLeafPublicContract(const sts::GameContext &gc);
}
