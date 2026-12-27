#pragma once
// Random maps for the AI's whole-game generators (re/tasks/ai.md AI-13, AI-19): the port's random map generator
// (h3::rmg::GenerateToFile, diff-tested byte for byte against the image's generateToFile by Diff_RmgGenerate /
// Diff_RmgGenerateFile) writes the .h3m stream; both sides of the E2E stands then load the same bytes through newMap.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/rmg/generator.h"

namespace rmgtest {

// One map of the request with the seed (the value time() returns in the original): the inflated .h3m stream. false: no
// game data, the generator failed or refused (error says which).
bool GenerateMapBytes(h3::rmg::GeneratorRequest request, int32_t seed, std::vector<uint8_t>& inflated, std::string& error);

}  // namespace rmgtest
