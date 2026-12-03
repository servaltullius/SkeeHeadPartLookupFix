#pragma once

#include <cstdint>

void TestLookup(std::uintptr_t imageBase, void (*sendMessage)(std::uint32_t));
