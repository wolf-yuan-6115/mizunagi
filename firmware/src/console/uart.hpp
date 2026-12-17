#pragma once

#include <span>

namespace mizunagi::uart {

void initialize();
bool read(char& byte);
bool write(std::span<const char> line);
void log(std::span<const char> line);
bool idle();

} // namespace mizunagi::uart
